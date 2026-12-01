// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_BACKGROUND_FILL_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_BACKGROUND_FILL_H_

#include <GLES2/gl2.h>

#include "flutter/fml/macros.h"

namespace flutter {

// A color, with components from 0 to 1 that aren't premultiplied by alpha.
struct Color {
  float red = 0;
  float green = 0;
  float blue = 0;
  float alpha = 0;

  bool operator==(const Color& other) const = default;
};

// Draws a background color behind content Flutter has rendered.
//
// The background is blended under the content in place, so the buffer can
// still be handed directly to the compositor. The OpenGL state is restored
// afterwards so the engine's renderer is unaffected.
//
// Used on the raster thread with the render context current.
class BackgroundFill {
 public:
  BackgroundFill() = default;
  ~BackgroundFill();

  // Draws |color| behind the premultiplied content of |framebuffer|, which is
  // |width| x |height| pixels.
  bool Apply(GLuint framebuffer, int width, int height, const Color& color);

 private:
  bool Initialize();

  bool initialized_ = false;
  GLuint program_ = 0;
  GLuint vertex_buffer_ = 0;
  GLint position_location_ = -1;
  GLint color_location_ = -1;

  FML_DISALLOW_COPY_AND_ASSIGN(BackgroundFill);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_BACKGROUND_FILL_H_
