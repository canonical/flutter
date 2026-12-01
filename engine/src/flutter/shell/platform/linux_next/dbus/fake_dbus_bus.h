// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_DBUS_FAKE_DBUS_BUS_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_DBUS_FAKE_DBUS_BUS_H_

#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "flutter/fml/unique_fd.h"
#include "flutter/shell/platform/linux_next/dbus/dbus_message.h"
#include "flutter/shell/platform/linux_next/event_loop.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {

// The bus end of a connection.
class FakeBus {
 public:
  FakeBus() {
    int fds[2];
    EXPECT_EQ(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds), 0);
    bus_fd_.reset(fds[0]);
    client_fd_.reset(fds[1]);
  }

  // Uses |bus_fd|, the bus end of an accepted connection.
  explicit FakeBus(fml::UniqueFD bus_fd) : bus_fd_(std::move(bus_fd)) {}

  fml::UniqueFD TakeClientFd() { return std::move(client_fd_); }

  // Reads until |count| bytes are available, returning false on timeout.
  bool Fill(size_t count) {
    while (input_.size() < count) {
      pollfd fd = {bus_fd_.get(), POLLIN, 0};
      if (poll(&fd, 1, 1000) != 1) {
        return false;
      }
      uint8_t buffer[4096];
      ssize_t result = read(bus_fd_.get(), buffer, sizeof(buffer));
      if (result <= 0) {
        return false;
      }
      input_.insert(input_.end(), buffer, buffer + result);
    }
    return true;
  }

  // Reads the authentication and replies OK, agreeing to pass file
  // descriptors if asked.
  std::string Authenticate() {
    const std::string kEnd = "BEGIN\r\n";
    while (true) {
      std::string text(input_.begin(), input_.end());
      size_t end = text.find(kEnd);
      if (end != std::string::npos) {
        input_.erase(input_.begin(), input_.begin() + end + kEnd.size());
        Write("OK 1234deadbeef\r\n");
        if (text.find("NEGOTIATE_UNIX_FD\r\n") != std::string::npos) {
          Write("AGREE_UNIX_FD\r\n");
        }
        return text.substr(0, end + kEnd.size());
      }
      if (!Fill(input_.size() + 1)) {
        return "";
      }
    }
  }

  // Makes the bus report |owner| as the owner of |name|. GetNameOwner calls
  // for |name| are answered without being returned from ReadMessage.
  void SetNameOwner(const std::string& name, const std::string& owner) {
    name_owners_[name] = owner;
  }

  std::optional<DBusMessage> ReadMessage() {
    while (true) {
      std::optional<DBusMessage> message = ReadAnyMessage();
      if (!message.has_value() || !AnswerGetNameOwner(*message)) {
        return message;
      }
    }
  }

  // Returns a signal from the bus itself.
  static DBusMessage BusSignal(std::string member) {
    DBusMessage signal = DBusMessage::Signal(
        "/org/freedesktop/DBus", "org.freedesktop.DBus", std::move(member));
    signal.set_sender("org.freedesktop.DBus");
    return signal;
  }

  void Write(std::string_view text) {
    EXPECT_EQ(write(bus_fd_.get(), text.data(), text.size()),
              static_cast<ssize_t>(text.size()));
  }

  // Sends |message| with its attached file descriptors.
  void Send(const DBusMessage& message) {
    std::vector<uint8_t> data = message.Serialize(serial_++);
    iovec iov = {data.data(), data.size()};
    msghdr header = {};
    header.msg_iov = &iov;
    header.msg_iovlen = 1;
    std::vector<uint8_t> control;
    const std::vector<fml::UniqueFD>* fds = message.unix_fds();
    if (fds != nullptr && !fds->empty()) {
      control.resize(CMSG_SPACE(sizeof(int) * fds->size()));
      header.msg_control = control.data();
      header.msg_controllen = control.size();
      cmsghdr* cmsg = CMSG_FIRSTHDR(&header);
      cmsg->cmsg_level = SOL_SOCKET;
      cmsg->cmsg_type = SCM_RIGHTS;
      cmsg->cmsg_len = CMSG_LEN(sizeof(int) * fds->size());
      for (size_t i = 0; i < fds->size(); i++) {
        int fd = (*fds)[i].get();
        std::memcpy(CMSG_DATA(cmsg) + i * sizeof(int), &fd, sizeof(fd));
      }
    }
    EXPECT_EQ(sendmsg(bus_fd_.get(), &header, 0),
              static_cast<ssize_t>(data.size()));
  }

  // Completes the connection setup.
  void Start() {
    EXPECT_NE(Authenticate().find("AUTH EXTERNAL "), std::string::npos);
    std::optional<DBusMessage> hello = ReadMessage();
    ASSERT_TRUE(hello.has_value());
    EXPECT_EQ(hello->member(), "Hello");
    DBusMessage reply = DBusMessage::MethodReturn(*hello);
    reply.writer().WriteString(":1.42");
    Send(reply);
  }

  void Close() { bus_fd_.reset(); }

  // True if the client has sent data that hasn't been read.
  bool HasInput() {
    if (!input_.empty()) {
      return true;
    }
    pollfd fd = {bus_fd_.get(), POLLIN, 0};
    return poll(&fd, 1, 0) == 1;
  }

 private:
  std::optional<DBusMessage> ReadAnyMessage() {
    if (!Fill(16)) {
      return std::nullopt;
    }
    size_t length = DBusMessage::GetLength(input_.data(), input_.size());
    if (length == 0 || !Fill(length)) {
      return std::nullopt;
    }
    std::optional<DBusMessage> message =
        DBusMessage::Parse(input_.data(), length);
    input_.erase(input_.begin(), input_.begin() + length);
    return message;
  }

  bool AnswerGetNameOwner(const DBusMessage& message) {
    if (message.type() != DBusMessage::Type::kMethodCall ||
        message.destination() != "org.freedesktop.DBus" ||
        message.member() != "GetNameOwner") {
      return false;
    }
    std::string name;
    if (!message.reader().ReadString(&name)) {
      return false;
    }
    auto it = name_owners_.find(name);
    if (it == name_owners_.end()) {
      return false;
    }
    DBusMessage reply = DBusMessage::MethodReturn(message);
    reply.set_sender("org.freedesktop.DBus");
    reply.writer().WriteString(it->second);
    Send(reply);
    return true;
  }

  fml::UniqueFD bus_fd_;
  fml::UniqueFD client_fd_;
  std::vector<uint8_t> input_;
  std::map<std::string, std::string> name_owners_;
  uint32_t serial_ = 1;
};

// Runs |loop| until |condition| is true.
template <typename Condition>
bool RunUntil(EventLoop& loop, Condition condition) {
  auto deadline = EventLoop::Clock::now() + std::chrono::seconds(5);
  while (!condition()) {
    if (EventLoop::Clock::now() > deadline) {
      return false;
    }
    loop.PostTask([]() {},
                  EventLoop::Clock::now() + std::chrono::milliseconds(10));
    loop.Iterate(true);
  }
  return true;
}

}  // namespace testing
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_DBUS_FAKE_DBUS_BUS_H_
