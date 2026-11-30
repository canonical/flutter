// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/utf8.h"

#include "flutter/fml/string_conversion.h"

namespace flutter {

std::string SanitizeUtf8(std::string_view text, bool replace_nul) {
  // The conversions replace invalid sequences with U+FFFD and round trip
  // valid UTF-8 unchanged.
  std::string result = fml::Utf16ToUtf8(fml::Utf8ToUtf16(text));
  if (!replace_nul || result.find('\0') == std::string::npos) {
    return result;
  }

  std::string replaced;
  replaced.reserve(result.size());
  for (char c : result) {
    if (c == '\0') {
      replaced += "\xef\xbf\xbd";
    } else {
      replaced += c;
    }
  }
  return replaced;
}

std::string_view TruncateUtf8(std::string_view text, size_t max_length) {
  if (text.size() <= max_length) {
    return text;
  }

  // Back up over continuation bytes to the start of the sequence that crosses
  // the limit.
  size_t length = max_length;
  while (length > 0 &&
         (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80) {
    length--;
  }
  return text.substr(0, length);
}

}  // namespace flutter
