// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/external_texture.h"

#include <cstdint>
#include <limits>

#include "gtest/gtest.h"

namespace flutter {
namespace testing {

TEST(PixelBufferLayoutTest, PackedRows) {
  std::optional<PixelBufferLayout> layout = GetPixelBufferLayout(2, 3, 0, 16);
  ASSERT_TRUE(layout.has_value());
  EXPECT_EQ(layout->row_bytes, 8u);
  EXPECT_EQ(layout->packed_row_bytes, 8u);
}

TEST(PixelBufferLayoutTest, PaddedRows) {
  std::optional<PixelBufferLayout> layout = GetPixelBufferLayout(2, 3, 12, 16);
  ASSERT_TRUE(layout.has_value());
  EXPECT_EQ(layout->row_bytes, 12u);
  EXPECT_EQ(layout->packed_row_bytes, 8u);
}

TEST(PixelBufferLayoutTest, Empty) {
  EXPECT_FALSE(GetPixelBufferLayout(0, 3, 0, 16).has_value());
  EXPECT_FALSE(GetPixelBufferLayout(2, 0, 0, 16).has_value());
}

TEST(PixelBufferLayoutTest, LargerThanMaxSize) {
  EXPECT_TRUE(GetPixelBufferLayout(16, 16, 0, 16).has_value());
  EXPECT_FALSE(GetPixelBufferLayout(17, 16, 0, 16).has_value());
  EXPECT_FALSE(GetPixelBufferLayout(16, 17, 0, 16).has_value());

  // Sizes are passed to GL as GLsizei.
  size_t too_large =
      static_cast<size_t>(std::numeric_limits<int32_t>::max()) + 1;
  EXPECT_FALSE(GetPixelBufferLayout(too_large, 1, 0, SIZE_MAX).has_value());
  EXPECT_FALSE(GetPixelBufferLayout(1, too_large, 0, SIZE_MAX).has_value());
}

TEST(PixelBufferLayoutTest, OverlappingRows) {
  EXPECT_FALSE(GetPixelBufferLayout(2, 3, 7, 16).has_value());
}

TEST(PixelBufferLayoutTest, Unaddressable) {
  // The last row ends at the end of the address space.
  EXPECT_TRUE(GetPixelBufferLayout(1, 2, SIZE_MAX - 4, 16).has_value());
  EXPECT_FALSE(GetPixelBufferLayout(1, 2, SIZE_MAX - 3, 16).has_value());
  EXPECT_FALSE(GetPixelBufferLayout(16, 16, SIZE_MAX / 8, 16).has_value());

  // The distance between rows doesn't matter if there is only one.
  EXPECT_TRUE(GetPixelBufferLayout(1, 1, SIZE_MAX, 16).has_value());
}

}  // namespace testing
}  // namespace flutter
