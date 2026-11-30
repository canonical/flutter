// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/x11/latin1.h"

#include <string>

#include "gtest/gtest.h"

namespace flutter {
namespace testing {

TEST(Latin1Test, Utf8ToLatin1) {
  EXPECT_EQ(Utf8ToLatin1(""), "");
  EXPECT_EQ(Utf8ToLatin1("abc"), "abc");
  // U+00E9 and U+00FF are in Latin-1.
  EXPECT_EQ(Utf8ToLatin1("caf\xc3\xa9 \xc3\xbf"), "caf\xe9 \xff");
}

TEST(Latin1Test, Utf8ToLatin1Unrepresentable) {
  // U+20AC is outside Latin-1, and U+1F600 is a single character outside
  // the Basic Multilingual Plane.
  EXPECT_EQ(Utf8ToLatin1("a\xe2\x82\xac"
                         "b\xf0\x9f\x98\x80"
                         "c"),
            "a?b?c");
}

TEST(Latin1Test, Utf8ToLatin1Invalid) {
  EXPECT_EQ(Utf8ToLatin1("a\xff"
                         "b"),
            "a?b");
  EXPECT_EQ(Utf8ToLatin1("a\xc3"), "a?");
}

TEST(Latin1Test, Latin1ToUtf8) {
  EXPECT_EQ(Latin1ToUtf8(""), "");
  EXPECT_EQ(Latin1ToUtf8("abc"), "abc");
  EXPECT_EQ(Latin1ToUtf8("caf\xe9 \x80\xff"), "caf\xc3\xa9 \xc2\x80\xc3\xbf");
}

TEST(Latin1Test, RoundTrip) {
  std::string latin1;
  for (int c = 1; c < 256; c++) {
    latin1 += static_cast<char>(c);
  }
  EXPECT_EQ(Utf8ToLatin1(Latin1ToUtf8(latin1)), latin1);
}

}  // namespace testing
}  // namespace flutter
