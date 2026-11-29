// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/fml/string_conversion.h"

#include "gtest/gtest.h"

namespace fml {
namespace testing {

TEST(StringConversion, Utf16ToUtf16Empty) {
  EXPECT_EQ(Utf8ToUtf16(""), u"");
}

TEST(StringConversion, Utf8ToUtf16Ascii) {
  EXPECT_EQ(Utf8ToUtf16("abc123"), u"abc123");
}

TEST(StringConversion, Utf8ToUtf16Unicode) {
  EXPECT_EQ(Utf8ToUtf16("\xe2\x98\x83"), u"\x2603");
}

TEST(StringConversion, Utf16ToUtf8Empty) {
  EXPECT_EQ(Utf16ToUtf8(u""), "");
}

TEST(StringConversion, Utf16ToUtf8Ascii) {
  EXPECT_EQ(Utf16ToUtf8(u"abc123"), "abc123");
}

TEST(StringConversion, Utf16ToUtf8Unicode) {
  EXPECT_EQ(Utf16ToUtf8(u"\x2603"), "\xe2\x98\x83");
}

TEST(StringConversion, Utf8ToUtf16SupplementaryPlane) {
  EXPECT_EQ(Utf8ToUtf16("\xf0\x9f\x98\x80"), u"\xd83d\xde00");
}

TEST(StringConversion, Utf8ToUtf16EmbeddedNul) {
  EXPECT_EQ(Utf8ToUtf16(std::string_view("a\0b", 3)),
            std::u16string(u"a\0b", 3));
}

TEST(StringConversion, Utf8ToUtf16UsesViewLength) {
  EXPECT_EQ(Utf8ToUtf16(std::string_view("abc", 2)), u"ab");
}

TEST(StringConversion, Utf8ToUtf16Invalid) {
  // Invalid lead byte.
  EXPECT_EQ(Utf8ToUtf16("z\xffz"), u"z\xfffdz");
  // Unexpected continuation byte.
  EXPECT_EQ(Utf8ToUtf16("\x80"), u"\xfffd");
  // Truncated sequences, at the end and followed by another character.
  EXPECT_EQ(Utf8ToUtf16("\xe2\x98"), u"\xfffd");
  EXPECT_EQ(Utf8ToUtf16("\xe2\x98z"), u"\xfffdz");
  // Overlong encoding.
  EXPECT_EQ(Utf8ToUtf16("\xc0\xaf"), u"\xfffd\xfffd");
  EXPECT_EQ(Utf8ToUtf16("\xe0\x80\xaf"), u"\xfffd\xfffd\xfffd");
  // Encoded surrogate.
  EXPECT_EQ(Utf8ToUtf16("\xed\xa0\x80"), u"\xfffd\xfffd\xfffd");
  // Above U+10FFFF.
  EXPECT_EQ(Utf8ToUtf16("\xf4\x90\x80\x80"), u"\xfffd\xfffd\xfffd\xfffd");
}

TEST(StringConversion, Utf16ToUtf8SupplementaryPlane) {
  EXPECT_EQ(Utf16ToUtf8(u"\xd83d\xde00"), "\xf0\x9f\x98\x80");
}

TEST(StringConversion, Utf16ToUtf8EmbeddedNul) {
  EXPECT_EQ(Utf16ToUtf8(std::u16string_view(u"a\0b", 3)),
            std::string("a\0b", 3));
}

TEST(StringConversion, Utf16ToUtf8UnpairedSurrogates) {
  EXPECT_EQ(Utf16ToUtf8(u"\xd83d"), "\xef\xbf\xbd");
  EXPECT_EQ(Utf16ToUtf8(u"\xde00"), "\xef\xbf\xbd");
  EXPECT_EQ(Utf16ToUtf8(u"\xd83dz"), "\xef\xbf\xbdz");
  EXPECT_EQ(Utf16ToUtf8(u"\xde00\xd83d"), "\xef\xbf\xbd\xef\xbf\xbd");
}

TEST(StringConversion, PathToUtf8) {
  EXPECT_EQ(PathToUtf8(std::filesystem::path("abc")), "abc");
  EXPECT_EQ(PathToUtf8(std::filesystem::path(u"\x2603")), "\xe2\x98\x83");
}

}  // namespace testing
}  // namespace fml
