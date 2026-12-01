// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/kms/kms_session.h"

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "flutter/shell/platform/linux_next/dbus/fake_dbus_bus.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {

namespace {

constexpr char kLogindOwner[] = ":1.5";
constexpr char kSessionPath[] = "/org/freedesktop/login1/session/_31";

// /dev/null is used as the device taken from logind.
constexpr uint32_t kNullMajor = 1;
constexpr uint32_t kNullMinor = 3;

class ScopedEnv {
 public:
  ScopedEnv(const char* name, const std::string& value) : name_(name) {
    const char* old = getenv(name);
    if (old != nullptr) {
      old_value_ = old;
    }
    setenv(name, value.c_str(), 1);
  }
  ~ScopedEnv() {
    if (old_value_.has_value()) {
      setenv(name_, old_value_->c_str(), 1);
    } else {
      unsetenv(name_);
    }
  }

 private:
  const char* name_;
  std::optional<std::string> old_value_;
};

// Answers the calls made by KmsSession::Create and OpenDevice.
void ServeLogind(FakeBus* bus) {
  bus->Start();
  while (true) {
    std::optional<DBusMessage> message = bus->ReadMessage();
    ASSERT_TRUE(message.has_value());
    if (message->member() == "AddMatch") {
      continue;
    }
    DBusMessage reply = DBusMessage::MethodReturn(*message);
    reply.set_sender(kLogindOwner);
    if (message->member() == "GetSession") {
      reply.writer().WriteObjectPath(kSessionPath);
    } else if (message->member() == "Get") {
      DBusReader reader = message->reader();
      std::string interface, name;
      ASSERT_TRUE(reader.ReadString(&interface));
      ASSERT_TRUE(reader.ReadString(&name));
      if (name == "Seat") {
        reply.writer().OpenVariant("(so)");
        reply.writer().OpenStruct();
        reply.writer().WriteString("seat0");
        reply.writer().WriteObjectPath("/org/freedesktop/login1/seat/seat0");
        reply.writer().CloseStruct();
      } else {
        reply.writer().OpenVariant("b");
        reply.writer().WriteBoolean(name == "Active");
      }
      reply.writer().CloseVariant();
    } else if (message->member() == "TakeDevice") {
      std::vector<fml::UniqueFD> fds;
      fds.emplace_back(open("/dev/null", O_RDWR | O_CLOEXEC));
      reply.writer().WriteUnixFd(0);
      reply.writer().WriteBoolean(false);
      reply.set_unix_fds(std::move(fds));
    } else if (message->member() != "TakeControl") {
      ADD_FAILURE() << "Unexpected call " << message->member();
    }
    bus->Send(reply);
    if (message->member() == "TakeDevice") {
      return;
    }
  }
}

DBusMessage PauseDevice(const std::string& sender, uint32_t minor) {
  DBusMessage signal = DBusMessage::Signal(
      kSessionPath, "org.freedesktop.login1.Session", "PauseDevice");
  signal.set_sender(sender);
  signal.writer().WriteUInt32(kNullMajor);
  signal.writer().WriteUInt32(minor);
  signal.writer().WriteString("pause");
  return signal;
}

}  // namespace

class KmsSessionTest : public ::testing::Test {
 protected:
  void SetUp() override {
    std::string name = "flutter-kms-session-test-" + std::to_string(getpid());
    listen_fd_.reset(socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
    ASSERT_TRUE(listen_fd_.is_valid());
    sockaddr_un address = {};
    address.sun_family = AF_UNIX;
    memcpy(address.sun_path + 1, name.data(), name.size());
    socklen_t length = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) +
                                              1 + name.size());
    ASSERT_EQ(
        bind(listen_fd_.get(), reinterpret_cast<sockaddr*>(&address), length),
        0);
    ASSERT_EQ(listen(listen_fd_.get(), 1), 0);
    session_id_env_.emplace("XDG_SESSION_ID", "31");

    // Initialization blocks on replies, so logind runs on another thread.
    std::thread logind([this]() {
      fml::UniqueFD bus_fd(
          accept4(listen_fd_.get(), nullptr, nullptr, SOCK_CLOEXEC));
      ASSERT_TRUE(bus_fd.is_valid());
      bus_ = std::make_unique<FakeBus>(std::move(bus_fd));
      bus_->SetNameOwner("org.freedesktop.login1", kLogindOwner);
      ServeLogind(bus_.get());
    });
    session_ = KmsSession::Create(&loop_, "unix:abstract=" + name);
    fd_ = session_->OpenDevice("/dev/null", O_RDWR);
    logind.join();
    ASSERT_TRUE(fd_.is_valid());
    ASSERT_TRUE(session_->active());
  }

  void TearDown() override {
    if (fd_.is_valid()) {
      session_->CloseDevice(fd_.release());
    }
  }

  // Returns the PauseDeviceComplete calls received.
  std::vector<uint32_t> ReadPauseDeviceComplete() {
    // Let the session handle any signals sent.
    auto deadline = EventLoop::Clock::now() + std::chrono::milliseconds(100);
    RunUntil(loop_,
             [deadline]() { return EventLoop::Clock::now() > deadline; });
    std::vector<uint32_t> minors;
    while (bus_->HasInput()) {
      std::optional<DBusMessage> message = bus_->ReadMessage();
      if (!message.has_value()) {
        break;
      }
      if (message->member() == "PauseDeviceComplete") {
        DBusReader reader = message->reader();
        uint32_t major = 0, minor = 0;
        EXPECT_TRUE(reader.ReadUInt32(&major));
        EXPECT_TRUE(reader.ReadUInt32(&minor));
        EXPECT_EQ(major, kNullMajor);
        minors.push_back(minor);
      }
    }
    return minors;
  }

  EventLoop loop_;
  fml::UniqueFD listen_fd_;
  std::optional<ScopedEnv> session_id_env_;
  std::unique_ptr<FakeBus> bus_;
  std::unique_ptr<KmsSession> session_;
  fml::UniqueFD fd_;
};

TEST_F(KmsSessionTest, OnlyAcceptsSignalsFromLogind) {
  bus_->Send(PauseDevice(":1.99", kNullMinor));
  EXPECT_TRUE(ReadPauseDeviceComplete().empty());

  bus_->Send(PauseDevice(kLogindOwner, kNullMinor));
  EXPECT_EQ(ReadPauseDeviceComplete(), std::vector<uint32_t>{kNullMinor});
}

TEST_F(KmsSessionTest, IgnoresDevicesNotTaken) {
  bus_->Send(PauseDevice(kLogindOwner, kNullMinor + 1));
  EXPECT_TRUE(ReadPauseDeviceComplete().empty());

  session_->CloseDevice(fd_.release());
  bus_->Send(PauseDevice(kLogindOwner, kNullMinor));
  EXPECT_TRUE(ReadPauseDeviceComplete().empty());
}

TEST_F(KmsSessionTest, InactiveWhenLogindLost) {
  bus_->Close();
  EXPECT_TRUE(RunUntil(loop_, [this]() { return !session_->active(); }));
}

}  // namespace testing
}  // namespace flutter
