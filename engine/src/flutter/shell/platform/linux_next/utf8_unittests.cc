// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/utf8.h"

#include "gtest/gtest.h"

namespace flutter {
namespace testing {

TEST(Utf8Test, SanitizeValid) {
  EXPECT_EQ(SanitizeUtf8(""), "");
  EXPECT_EQ(SanitizeUtf8("abc"), "abc");
  EXPECT_EQ(SanitizeUtf8("\xe2\x98\x83\xf0\x9f\x98\x80"),
            "\xe2\x98\x83\xf0\x9f\x98\x80");
}

TEST(Utf8Test, SanitizeInvalid) {
  EXPECT_EQ(SanitizeUtf8("z\xffz"), "z\xef\xbf\xbdz");
  EXPECT_EQ(SanitizeUtf8("\xe2\x98"), "\xef\xbf\xbd");
  EXPECT_EQ(SanitizeUtf8("\xed\xa0\x80"),
            "\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd");
}

TEST(Utf8Test, SanitizeNul) {
  std::string_view text("z\0z", 3);
  EXPECT_EQ(SanitizeUtf8(text), std::string(text));
  EXPECT_EQ(SanitizeUtf8(text, true), "z\xef\xbf\xbdz");
}

TEST(Utf8Test, Truncate) {
  EXPECT_EQ(TruncateUtf8("abc", 5), "abc");
  EXPECT_EQ(TruncateUtf8("abc", 3), "abc");
  EXPECT_EQ(TruncateUtf8("abc", 2), "ab");
  EXPECT_EQ(TruncateUtf8("abc", 0), "");
  // U+2603 is three bytes and isn't split.
  EXPECT_EQ(TruncateUtf8("z\xe2\x98\x83", 4), "z\xe2\x98\x83");
  EXPECT_EQ(TruncateUtf8("z\xe2\x98\x83", 3), "z");
  EXPECT_EQ(TruncateUtf8("z\xe2\x98\x83", 2), "z");
  EXPECT_EQ(TruncateUtf8("z\xe2\x98\x83z", 4), "z\xe2\x98\x83");
}

}  // namespace testing
}  // namespace flutter
