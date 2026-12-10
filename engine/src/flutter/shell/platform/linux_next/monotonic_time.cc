// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/monotonic_time.h"

#include <ctime>

namespace flutter {

uint64_t MonotonicMicros() {
  timespec time;
  clock_gettime(CLOCK_MONOTONIC, &time);
  return static_cast<uint64_t>(time.tv_sec) * 1000000 + time.tv_nsec / 1000;
}

uint64_t EventTimeToMicros(uint32_t time, uint64_t now) {
  constexpr uint32_t kMaxEventAge = 10000;
  uint64_t now_millis = now / 1000;
  uint32_t age = static_cast<uint32_t>(now_millis) - time;
  if (age > kMaxEventAge) {
    return now;
  }
  return (now_millis - age) * 1000;
}

}  // namespace flutter
