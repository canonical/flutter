// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/background_fill.h"

#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#include <cstdint>
#include <memory>

#include "flutter/shell/platform/linux_next/egl_manager.h"
#include "flutter/shell/platform/linux_next/gpu_device.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {

namespace {

constexpr int kSize = 4;

// A framebuffer in the render context, for drawing into and reading back.
class TestFramebuffer {
 public:
  TestFramebuffer() {
    glGenRenderbuffers(1, &color_);
    glBindRenderbuffer(GL_RENDERBUFFER, color_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8_OES, kSize, kSize);
    glGenFramebuffers(1, &framebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                              GL_RENDERBUFFER, color_);
  }

  ~TestFramebuffer() {
    glDeleteFramebuffers(1, &framebuffer_);
    glDeleteRenderbuffers(1, &color_);
  }

  GLuint framebuffer() const { return framebuffer_; }

  // Fills the framebuffer with a premultiplied color, as Flutter's content.
  void Clear(float red, float green, float blue, float alpha) {
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glClearColor(red, green, blue, alpha);
    glClear(GL_COLOR_BUFFER_BIT);
  }

  // Returns the color of a pixel as RGBA bytes.
  uint32_t ReadPixel() {
    uint8_t pixel[4] = {};
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    return (pixel[0] << 24) | (pixel[1] << 16) | (pixel[2] << 8) | pixel[3];
  }

 private:
  GLuint color_ = 0;
  GLuint framebuffer_ = 0;
};

class BackgroundFillTest : public ::testing::Test {
 protected:
  void SetUp() override {
    gpu_ = GpuDevice::Create();
    if (!gpu_) {
      GTEST_SKIP() << "No GPU available";
    }
    egl_ = EGLManager::Create(gpu_.get());
    ASSERT_NE(egl_, nullptr);
    ASSERT_TRUE(egl_->MakeRenderContextCurrent());
    framebuffer_ = std::make_unique<TestFramebuffer>();
  }

  void TearDown() override {
    if (egl_) {
      fill_.reset();
      framebuffer_.reset();
      egl_->ClearCurrent();
    }
  }

  std::unique_ptr<GpuDevice> gpu_;
  std::unique_ptr<EGLManager> egl_;
  std::unique_ptr<TestFramebuffer> framebuffer_;
  std::unique_ptr<BackgroundFill> fill_ = std::make_unique<BackgroundFill>();
};

}  // namespace

TEST_F(BackgroundFillTest, FillsTransparentContent) {
  framebuffer_->Clear(0, 0, 0, 0);
  ASSERT_TRUE(fill_->Apply(framebuffer_->framebuffer(), kSize, kSize,
                           {.red = 0, .green = 0, .blue = 0, .alpha = 1}));
  EXPECT_EQ(framebuffer_->ReadPixel(), 0x000000ffu);
}

TEST_F(BackgroundFillTest, LeavesOpaqueContent) {
  framebuffer_->Clear(1, 0, 0, 1);
  ASSERT_TRUE(fill_->Apply(framebuffer_->framebuffer(), kSize, kSize,
                           {.red = 0, .green = 0, .blue = 1, .alpha = 1}));
  EXPECT_EQ(framebuffer_->ReadPixel(), 0xff0000ffu);
}

TEST_F(BackgroundFillTest, BlendsBehindTranslucentContent) {
  // Half transparent red, premultiplied.
  framebuffer_->Clear(0.5, 0, 0, 0.5);
  ASSERT_TRUE(fill_->Apply(framebuffer_->framebuffer(), kSize, kSize,
                           {.red = 0, .green = 0, .blue = 1, .alpha = 1}));
  uint32_t pixel = framebuffer_->ReadPixel();
  EXPECT_NEAR((pixel >> 24) & 0xff, 0x80, 1);
  EXPECT_EQ((pixel >> 16) & 0xff, 0u);
  EXPECT_NEAR((pixel >> 8) & 0xff, 0x80, 1);
  EXPECT_EQ(pixel & 0xff, 0xffu);
}

TEST_F(BackgroundFillTest, TransparentBackgroundLeavesContent) {
  framebuffer_->Clear(0, 0, 0, 0);
  ASSERT_TRUE(fill_->Apply(framebuffer_->framebuffer(), kSize, kSize,
                           {.red = 1, .green = 1, .blue = 1, .alpha = 0}));
  EXPECT_EQ(framebuffer_->ReadPixel(), 0x00000000u);
}

TEST_F(BackgroundFillTest, PremultipliesTranslucentBackground) {
  framebuffer_->Clear(0, 0, 0, 0);
  ASSERT_TRUE(fill_->Apply(framebuffer_->framebuffer(), kSize, kSize,
                           {.red = 1, .green = 1, .blue = 1, .alpha = 0.5}));
  uint32_t pixel = framebuffer_->ReadPixel();
  EXPECT_NEAR((pixel >> 24) & 0xff, 0x80, 1);
  EXPECT_NEAR((pixel >> 16) & 0xff, 0x80, 1);
  EXPECT_NEAR((pixel >> 8) & 0xff, 0x80, 1);
  EXPECT_NEAR(pixel & 0xff, 0x80, 1);
}

TEST_F(BackgroundFillTest, RestoresBlendState) {
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  framebuffer_->Clear(0, 0, 0, 0);
  ASSERT_TRUE(fill_->Apply(framebuffer_->framebuffer(), kSize, kSize,
                           {.red = 0, .green = 0, .blue = 0, .alpha = 1}));
  EXPECT_TRUE(glIsEnabled(GL_BLEND));
  GLint src = 0;
  GLint dst = 0;
  glGetIntegerv(GL_BLEND_SRC_RGB, &src);
  glGetIntegerv(GL_BLEND_DST_RGB, &dst);
  EXPECT_EQ(src, GL_SRC_ALPHA);
  EXPECT_EQ(dst, GL_ONE_MINUS_SRC_ALPHA);
}

}  // namespace testing
}  // namespace flutter
