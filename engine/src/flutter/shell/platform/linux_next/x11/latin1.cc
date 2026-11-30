// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/x11/latin1.h"

#include <cstdint>

#include "flutter/fml/string_conversion.h"

namespace flutter {

namespace {

bool IsHighSurrogate(char16_t c) {
  return c >= 0xd800 && c <= 0xdbff;
}

bool IsLowSurrogate(char16_t c) {
  return c >= 0xdc00 && c <= 0xdfff;
}

}  // namespace

std::string Utf8ToLatin1(std::string_view text) {
  // Invalid UTF-8 is converted to U+FFFD.
  std::u16string utf16 = fml::Utf8ToUtf16(text);
  std::string result;
  result.reserve(utf16.size());
  for (size_t i = 0; i < utf16.size(); i++) {
    char16_t c = utf16[i];
    if (c <= 0xff) {
      result += static_cast<char>(c);
      continue;
    }
    result += '?';
    // A surrogate pair is a single character.
    if (IsHighSurrogate(c) && i + 1 < utf16.size() &&
        IsLowSurrogate(utf16[i + 1])) {
      i++;
    }
  }
  return result;
}

std::string Latin1ToUtf8(std::string_view text) {
  std::string result;
  result.reserve(text.size());
  for (char c : text) {
    uint8_t byte = static_cast<uint8_t>(c);
    if (byte < 0x80) {
      result += c;
    } else {
      result += static_cast<char>(0xc0 | (byte >> 6));
      result += static_cast<char>(0x80 | (byte & 0x3f));
    }
  }
  return result;
}

}  // namespace flutter
