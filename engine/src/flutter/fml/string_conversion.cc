// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/fml/string_conversion.h"

#include <cstdint>
#include <sstream>
#include <string>

namespace fml {

namespace {

constexpr char32_t kReplacementCharacter = 0xFFFD;

bool IsHighSurrogate(char16_t c) {
  return c >= 0xD800 && c <= 0xDBFF;
}

bool IsLowSurrogate(char16_t c) {
  return c >= 0xDC00 && c <= 0xDFFF;
}

// Decodes the code point at |*index| in |string| and advances |*index| past
// it. Overlong, surrogate, out of range and truncated sequences decode to
// U+FFFD, consuming the maximal subpart of the sequence as recommended by the
// Unicode standard.
char32_t DecodeUtf8(std::string_view string, size_t* index) {
  uint8_t lead = static_cast<uint8_t>(string[*index]);
  (*index)++;
  if (lead < 0x80) {
    return lead;
  }

  size_t continuation_count;
  char32_t code_point;
  uint8_t lower = 0x80;
  uint8_t upper = 0xBF;
  if (lead >= 0xC2 && lead <= 0xDF) {
    continuation_count = 1;
    code_point = lead & 0x1F;
  } else if (lead >= 0xE0 && lead <= 0xEF) {
    continuation_count = 2;
    code_point = lead & 0x0F;
    if (lead == 0xE0) {
      lower = 0xA0;
    } else if (lead == 0xED) {
      upper = 0x9F;
    }
  } else if (lead >= 0xF0 && lead <= 0xF4) {
    continuation_count = 3;
    code_point = lead & 0x07;
    if (lead == 0xF0) {
      lower = 0x90;
    } else if (lead == 0xF4) {
      upper = 0x8F;
    }
  } else {
    return kReplacementCharacter;
  }

  for (size_t i = 0; i < continuation_count; i++) {
    if (*index >= string.size()) {
      return kReplacementCharacter;
    }
    uint8_t byte = static_cast<uint8_t>(string[*index]);
    if (byte < lower || byte > upper) {
      return kReplacementCharacter;
    }
    lower = 0x80;
    upper = 0xBF;
    code_point = (code_point << 6) | (byte & 0x3F);
    (*index)++;
  }

  return code_point;
}

void AppendUtf8(char32_t code_point, std::string* string) {
  if (code_point < 0x80) {
    string->push_back(static_cast<char>(code_point));
  } else if (code_point < 0x800) {
    string->push_back(static_cast<char>(0xC0 | (code_point >> 6)));
    string->push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else if (code_point < 0x10000) {
    string->push_back(static_cast<char>(0xE0 | (code_point >> 12)));
    string->push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    string->push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else {
    string->push_back(static_cast<char>(0xF0 | (code_point >> 18)));
    string->push_back(static_cast<char>(0x80 | ((code_point >> 12) & 0x3F)));
    string->push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    string->push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  }
}

}  // namespace

std::string Join(const std::vector<std::string>& vec, const char* delim) {
  std::stringstream res;
  for (size_t i = 0; i < vec.size(); ++i) {
    res << vec[i];
    if (i < vec.size() - 1) {
      res << delim;
    }
  }
  return res.str();
}

std::string Utf16ToUtf8(const std::u16string_view string) {
  std::string result;
  result.reserve(string.size());
  for (size_t i = 0; i < string.size(); i++) {
    char32_t code_point = string[i];
    if (IsHighSurrogate(string[i]) && i + 1 < string.size() &&
        IsLowSurrogate(string[i + 1])) {
      code_point =
          0x10000 + ((string[i] - 0xD800) << 10) + (string[i + 1] - 0xDC00);
      i++;
    } else if (IsHighSurrogate(string[i]) || IsLowSurrogate(string[i])) {
      code_point = kReplacementCharacter;
    }
    AppendUtf8(code_point, &result);
  }
  return result;
}

std::u16string Utf8ToUtf16(const std::string_view string) {
  std::u16string result;
  result.reserve(string.size());
  size_t index = 0;
  while (index < string.size()) {
    char32_t code_point = DecodeUtf8(string, &index);
    if (code_point < 0x10000) {
      result.push_back(static_cast<char16_t>(code_point));
    } else {
      code_point -= 0x10000;
      result.push_back(static_cast<char16_t>(0xD800 + (code_point >> 10)));
      result.push_back(static_cast<char16_t>(0xDC00 + (code_point & 0x3FF)));
    }
  }
  return result;
}

std::string PathToUtf8(const std::filesystem::path& path) {
  const std::u8string path_u8 = path.u8string();
  return std::string(path_u8.begin(), path_u8.end());
}

}  // namespace fml
