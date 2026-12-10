// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_MONOTONIC_TIME_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_MONOTONIC_TIME_H_

#include <cstdint>

namespace flutter {

// Returns the current time on CLOCK_MONOTONIC in microseconds.
uint64_t MonotonicMicros();

// Converts an event time from the display server, which is in milliseconds
// and wraps every 49 days, to microseconds on CLOCK_MONOTONIC. Display servers
// on Linux use CLOCK_MONOTONIC for event times, but if this one doesn't |now|
// is used.
uint64_t EventTimeToMicros(uint32_t time, uint64_t now = MonotonicMicros());

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_MONOTONIC_TIME_H_
