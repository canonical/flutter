// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_X11_LATIN1_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_X11_LATIN1_H_

#include <string>
#include <string_view>

namespace flutter {

// Conversions for the X11 STRING type, which is ISO Latin-1 text.

// Converts UTF-8 |text| to Latin-1. Characters Latin-1 can't represent, and
// invalid UTF-8, become '?'.
std::string Utf8ToLatin1(std::string_view text);

// Converts Latin-1 |text| to UTF-8.
std::string Latin1ToUtf8(std::string_view text);

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_X11_LATIN1_H_
