// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/monotonic_time.h"

#include "gtest/gtest.h"

namespace flutter::testing {

TEST(MonotonicTimeTest, MonotonicMicrosIncreases) {
  uint64_t start = MonotonicMicros();
  EXPECT_GT(start, 0u);
  EXPECT_GE(MonotonicMicros(), start);
}

TEST(MonotonicTimeTest, RecentEventTime) {
  EXPECT_EQ(EventTimeToMicros(1995, 2000123), 1995000u);
  EXPECT_EQ(EventTimeToMicros(2000, 2000123), 2000000u);
}

TEST(MonotonicTimeTest, EventTimeWraps) {
  // 2^32 + 5 milliseconds, where the event time has wrapped to 5.
  uint64_t now = 4294967301000u;
  EXPECT_EQ(EventTimeToMicros(5, now), now);
  EXPECT_EQ(EventTimeToMicros(0xfffffffe, now), 4294967294000u);
}

TEST(MonotonicTimeTest, OldEventTimeUsesNow) {
  EXPECT_EQ(EventTimeToMicros(1000, 60000123), 60000123u);
}

TEST(MonotonicTimeTest, FutureEventTimeUsesNow) {
  EXPECT_EQ(EventTimeToMicros(2001, 2000123), 2000123u);
}

}  // namespace flutter::testing
