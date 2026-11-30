// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_UTF8_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_UTF8_H_

#include <cstddef>
#include <string>
#include <string_view>

namespace flutter {

// Returns |text| with invalid UTF-8 sequences replaced with U+FFFD. Use this
// on strings from other processes before passing them on to Dart or to
// protocols that require valid UTF-8. If |replace_nul| is true NUL characters
// are also replaced with U+FFFD, for protocols that don't allow them.
std::string SanitizeUtf8(std::string_view text, bool replace_nul = false);

// Returns the longest prefix of the UTF-8 string |text| that is at most
// |max_length| bytes and doesn't end in the middle of a multi-byte sequence.
std::string_view TruncateUtf8(std::string_view text, size_t max_length);

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_UTF8_H_
