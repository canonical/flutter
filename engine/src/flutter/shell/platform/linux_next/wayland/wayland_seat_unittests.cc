// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/wayland/wayland_seat.h"

#include <linux/input-event-codes.h>

#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/linux_next/event_loop.h"
#include "flutter/shell/platform/linux_next/monotonic_time.h"
#include "flutter/shell/platform/linux_next/testing/fake_wayland_compositor.h"
#include "flutter/shell/platform/linux_next/wayland/wayland_display.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter::testing {

namespace {

using ::testing::ElementsAre;
using ::testing::HasSubstr;
using ::testing::IsEmpty;

uint64_t MonotonicMillis() {
  return MonotonicMicros() / 1000;
}

class TestWindowDelegate : public Window::Delegate {
 public:
  void OnWindowConfigure() override {}
  void OnWindowClose() override {}
  void OnWindowPresented(uint64_t presentation_time_ns,
                         uint64_t refresh_ns) override {}
  void OnWindowFrameDone() override {}
};

// Records the events received, formatted as strings.
class TestInputHandler : public InputHandler {
 public:
  void OnPointerEnter(uint64_t time, double x, double y) override {
    Record(time) << "enter(" << x << ", " << y << ")";
  }

  void OnPointerLeave(uint64_t time) override { Record(time) << "leave"; }

  void OnPointerMotion(uint64_t time, double x, double y) override {
    Record(time) << "motion(" << x << ", " << y << ")";
  }

  void OnPointerButton(uint32_t serial,
                       uint64_t time,
                       uint32_t button,
                       bool pressed) override {
    Record(time) << "button(" << button << ", "
                 << (pressed ? "pressed" : "released") << ")";
  }

  void OnPointerScroll(uint64_t time, const PointerScroll& scroll) override {
    Record(time) << "scroll(" << scroll.source << ", " << scroll.dx << ", "
                 << scroll.dy << (scroll.stop ? ", stop" : "") << ")";
  }

  std::vector<std::string> TakeEvents() {
    std::vector<std::string> result;
    for (const auto& event : events_) {
      result.push_back(event.str());
    }
    events_.clear();
    return result;
  }

  std::vector<uint64_t> times;

 private:
  std::ostringstream& Record(uint64_t time) {
    times.push_back(time);
    events_.emplace_back();
    return events_.back();
  }

  std::vector<std::ostringstream> events_;
};

class WaylandSeatTest : public ::testing::Test {
 protected:
  void SetUp() override {
    compositor_.AddGlobal(&wl_seat_interface, 5);
    FlutterLinuxResult result;
    display_ = WaylandDisplay::Create(&event_loop_, &result);
    ASSERT_EQ(result, kFlutterLinuxResultSuccess);
    window_ = display_->CreateWindow(nullptr, &window_delegate_,
                                     {.width = 800, .height = 600});
    ASSERT_NE(window_, nullptr);
    window_->SetInputHandlers(&handler_, nullptr, nullptr);
    surface_ = compositor_.GetObject("wl_surface");

    compositor_.SendEvent(compositor_.GetObject("wl_seat"), "capabilities",
                          {UintArgument(WL_SEAT_CAPABILITY_POINTER)});
    Roundtrip();
    pointer_ = compositor_.GetObject("wl_pointer");
    ASSERT_NE(pointer_, nullptr);
  }

  void TearDown() override {
    if (window_) {
      window_->SetInputHandlers(nullptr, nullptr, nullptr);
    }
    window_.reset();
    display_.reset();
  }

  // Processes the events sent by the compositor, and has the compositor
  // process the requests made in response.
  void Roundtrip() {
    ASSERT_GE(wl_display_roundtrip(display_->display()), 0);
    ASSERT_GE(wl_display_roundtrip(display_->display()), 0);
  }

  void SendPointerEvent(const std::string& event,
                        std::vector<wl_argument> args = {}) {
    compositor_.SendEvent(pointer_, event, std::move(args));
  }

  void SendEnter(double x, double y) {
    SendPointerEvent("enter", {UintArgument(compositor_.NextSerial()),
                               ObjectArgument(surface_), FixedArgument(x),
                               FixedArgument(y)});
    SendPointerEvent("frame");
  }

  void SendAxis(uint32_t axis, double value) {
    SendPointerEvent("axis", {UintArgument(MonotonicMillis()),
                              UintArgument(axis), FixedArgument(value)});
  }

  FakeWaylandCompositor compositor_;
  EventLoop event_loop_;
  std::unique_ptr<WaylandDisplay> display_;
  TestWindowDelegate window_delegate_;
  std::unique_ptr<Window> window_;
  TestInputHandler handler_;
  wl_resource* surface_ = nullptr;
  wl_resource* pointer_ = nullptr;
};

}  // namespace

TEST_F(WaylandSeatTest, CanProcessEnterAndLeaveEvents) {
  SendEnter(10, 20);
  SendPointerEvent("leave", {UintArgument(compositor_.NextSerial()),
                             ObjectArgument(surface_)});
  SendPointerEvent("frame");
  Roundtrip();

  EXPECT_THAT(handler_.TakeEvents(), ElementsAre("enter(10, 20)", "leave"));
}

TEST_F(WaylandSeatTest, CanProcessMotionEvent) {
  SendEnter(10, 20);
  SendPointerEvent("motion", {UintArgument(MonotonicMillis()),
                              FixedArgument(15.5), FixedArgument(20.25)});
  SendPointerEvent("frame");
  Roundtrip();

  EXPECT_THAT(handler_.TakeEvents(),
              ElementsAre("enter(10, 20)", "motion(15.5, 20.25)"));
}

TEST_F(WaylandSeatTest, CanProcessButtonEvents) {
  SendEnter(10, 20);
  SendPointerEvent(
      "button",
      {UintArgument(compositor_.NextSerial()), UintArgument(MonotonicMillis()),
       UintArgument(BTN_LEFT), UintArgument(WL_POINTER_BUTTON_STATE_PRESSED)});
  SendPointerEvent("frame");
  SendPointerEvent(
      "button",
      {UintArgument(compositor_.NextSerial()), UintArgument(MonotonicMillis()),
       UintArgument(BTN_LEFT), UintArgument(WL_POINTER_BUTTON_STATE_RELEASED)});
  SendPointerEvent("frame");
  Roundtrip();

  EXPECT_THAT(handler_.TakeEvents(),
              ElementsAre("enter(10, 20)", "button(272, pressed)",
                          "button(272, released)"));
}

TEST_F(WaylandSeatTest, CanConvertEventTime) {
  SendEnter(10, 20);
  uint64_t time = MonotonicMillis() - 5;
  SendPointerEvent("motion",
                   {UintArgument(time), FixedArgument(11), FixedArgument(20)});
  Roundtrip();

  ASSERT_EQ(handler_.times.size(), 2u);
  EXPECT_EQ(handler_.times[1], time * 1000);
}

TEST_F(WaylandSeatTest, UsesCurrentTimeForOldEventTime) {
  SendEnter(10, 20);
  // Times from too long ago are assumed to use a different clock.
  SendPointerEvent("motion", {UintArgument(MonotonicMillis() - 60000),
                              FixedArgument(11), FixedArgument(20)});
  uint64_t start = MonotonicMicros();
  Roundtrip();
  uint64_t end = MonotonicMicros();

  ASSERT_EQ(handler_.times.size(), 2u);
  EXPECT_GE(handler_.times[1], start);
  EXPECT_LE(handler_.times[1], end);
}

TEST_F(WaylandSeatTest, GroupsScrollByFrame) {
  SendEnter(10, 20);
  SendPointerEvent("axis_source",
                   {UintArgument(WL_POINTER_AXIS_SOURCE_FINGER)});
  SendAxis(WL_POINTER_AXIS_VERTICAL_SCROLL, 3);
  SendAxis(WL_POINTER_AXIS_HORIZONTAL_SCROLL, -2);
  SendPointerEvent("frame");
  Roundtrip();

  EXPECT_THAT(handler_.TakeEvents(),
              ElementsAre("enter(10, 20)", "scroll(1, -2, 3)"));
}

TEST_F(WaylandSeatTest, CanProcessScrollStop) {
  SendEnter(10, 20);
  SendPointerEvent("axis_source",
                   {UintArgument(WL_POINTER_AXIS_SOURCE_FINGER)});
  SendPointerEvent("axis_stop",
                   {UintArgument(MonotonicMillis()),
                    UintArgument(WL_POINTER_AXIS_VERTICAL_SCROLL)});
  SendPointerEvent("frame");
  Roundtrip();

  EXPECT_THAT(handler_.TakeEvents(),
              ElementsAre("enter(10, 20)", "scroll(1, 0, 0, stop)"));
}

TEST_F(WaylandSeatTest, IgnoresDiscreteScroll) {
  SendEnter(10, 20);
  SendAxis(WL_POINTER_AXIS_VERTICAL_SCROLL, 10);
  SendPointerEvent(
      "axis_discrete",
      {UintArgument(WL_POINTER_AXIS_VERTICAL_SCROLL), IntArgument(1)});
  SendPointerEvent("frame");
  Roundtrip();

  EXPECT_THAT(handler_.TakeEvents(),
              ElementsAre("enter(10, 20)", "scroll(0, 0, 10)"));
}

TEST_F(WaylandSeatTest, LeaveSendsPendingScroll) {
  SendEnter(10, 20);
  SendAxis(WL_POINTER_AXIS_VERTICAL_SCROLL, 10);
  SendPointerEvent("leave", {UintArgument(compositor_.NextSerial()),
                             ObjectArgument(surface_)});
  Roundtrip();

  EXPECT_THAT(handler_.TakeEvents(),
              ElementsAre("enter(10, 20)", "scroll(0, 0, 10)", "leave"));
}

TEST_F(WaylandSeatTest, IgnoresEventsWithoutHandler) {
  window_->SetInputHandlers(nullptr, nullptr, nullptr);
  SendEnter(10, 20);
  SendPointerEvent("motion", {UintArgument(MonotonicMillis()),
                              FixedArgument(11), FixedArgument(20)});
  SendPointerEvent("frame");
  Roundtrip();

  EXPECT_THAT(handler_.TakeEvents(), IsEmpty());
}

TEST_F(WaylandSeatTest, RemovingHandlerClearsFocus) {
  SendEnter(10, 20);
  Roundtrip();
  window_->SetInputHandlers(nullptr, nullptr, nullptr);
  window_->SetInputHandlers(&handler_, nullptr, nullptr);
  SendPointerEvent("motion", {UintArgument(MonotonicMillis()),
                              FixedArgument(11), FixedArgument(20)});
  SendPointerEvent("frame");
  Roundtrip();

  EXPECT_THAT(handler_.TakeEvents(), ElementsAre("enter(10, 20)"));
}

TEST_F(WaylandSeatTest, RemovingPointerCapabilityLeaves) {
  SendEnter(10, 20);
  compositor_.SendEvent(compositor_.GetObject("wl_seat"), "capabilities",
                        {UintArgument(0)});
  Roundtrip();

  EXPECT_THAT(handler_.TakeEvents(), ElementsAre("enter(10, 20)", "leave"));
  EXPECT_THAT(compositor_.GetRequests("wl_pointer"), ElementsAre("release()"));
  EXPECT_THAT(compositor_.GetObjects("wl_pointer"), IsEmpty());
}

TEST_F(WaylandSeatTest, DoesNotUseAdditionalSeat) {
  wl_resource* seat = compositor_.GetObject("wl_seat");
  wl_global* other_global = compositor_.AddGlobal(&wl_seat_interface, 5);
  Roundtrip();
  std::vector<wl_resource*> seats = compositor_.GetObjects("wl_seat");
  ASSERT_EQ(seats.size(), 2u);
  wl_resource* other_seat = seats[0] == seat ? seats[1] : seats[0];

  fml::testing::LogCapture log;
  compositor_.SendEvent(other_seat, "name", {StringArgument("seat1")});
  compositor_.SendEvent(other_seat, "capabilities",
                        {UintArgument(WL_SEAT_CAPABILITY_POINTER)});
  Roundtrip();

  EXPECT_THAT(log.str(),
              HasSubstr("Ignoring additional Wayland seat \"seat1\""));
  EXPECT_THAT(compositor_.GetObjects("wl_pointer"), ElementsAre(pointer_));

  compositor_.RemoveGlobal(other_global);
  Roundtrip();

  EXPECT_THAT(compositor_.GetObjects("wl_seat"), ElementsAre(seat));
  EXPECT_NE(display_->seat(), nullptr);
}

TEST_F(WaylandSeatTest, WarnsAboutAdditionalSeatWithoutName) {
  fml::testing::LogCapture log;
  compositor_.AddGlobal(&wl_seat_interface, 1);
  Roundtrip();

  EXPECT_THAT(log.str(), HasSubstr("Ignoring additional Wayland seat"));
  EXPECT_EQ(compositor_.GetObjects("wl_seat").size(), 2u);
}

}  // namespace flutter::testing
