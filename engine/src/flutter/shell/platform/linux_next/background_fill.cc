// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/background_fill.h"

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/linux_next/gl_saved_state.h"

namespace flutter {

namespace {

constexpr char kVertexShader[] = R"(
attribute vec2 a_position;
void main() {
  gl_Position = vec4(a_position, 0.0, 1.0);
}
)";

constexpr char kFragmentShader[] = R"(
precision mediump float;

uniform vec4 u_color;

void main() {
  gl_FragColor = u_color;
}
)";

GLuint CompileShader(GLenum type, const char* source) {
  GLuint shader = glCreateShader(type);
  glShaderSource(shader, 1, &source, nullptr);
  glCompileShader(shader);
  GLint compiled = GL_FALSE;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
  if (compiled != GL_TRUE) {
    char log[1024] = {};
    glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
    FML_LOG(ERROR) << "Failed to compile background shader: " << log;
    glDeleteShader(shader);
    return 0;
  }
  return shader;
}

}  // namespace

BackgroundFill::~BackgroundFill() {
  // Called with the render context current, or after it has been destroyed
  // when the names no longer need deleting.
  if (vertex_buffer_ != 0) {
    glDeleteBuffers(1, &vertex_buffer_);
  }
  if (program_ != 0) {
    glDeleteProgram(program_);
  }
}

bool BackgroundFill::Initialize() {
  GLuint vertex_shader = CompileShader(GL_VERTEX_SHADER, kVertexShader);
  GLuint fragment_shader = CompileShader(GL_FRAGMENT_SHADER, kFragmentShader);
  if (vertex_shader == 0 || fragment_shader == 0) {
    glDeleteShader(vertex_shader);
    glDeleteShader(fragment_shader);
    return false;
  }
  program_ = glCreateProgram();
  glAttachShader(program_, vertex_shader);
  glAttachShader(program_, fragment_shader);
  glLinkProgram(program_);
  glDeleteShader(vertex_shader);
  glDeleteShader(fragment_shader);
  GLint linked = GL_FALSE;
  glGetProgramiv(program_, GL_LINK_STATUS, &linked);
  if (linked != GL_TRUE) {
    char log[1024] = {};
    glGetProgramInfoLog(program_, sizeof(log), nullptr, log);
    FML_LOG(ERROR) << "Failed to link background shader: " << log;
    return false;
  }
  position_location_ = glGetAttribLocation(program_, "a_position");
  color_location_ = glGetUniformLocation(program_, "u_color");

  // A triangle covering the viewport.
  static constexpr GLfloat kVertices[] = {-1, -1, 3, -1, -1, 3};
  GLint array_buffer = 0;
  glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &array_buffer);
  glGenBuffers(1, &vertex_buffer_);
  glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer_);
  glBufferData(GL_ARRAY_BUFFER, sizeof(kVertices), kVertices, GL_STATIC_DRAW);
  glBindBuffer(GL_ARRAY_BUFFER, array_buffer);
  return true;
}

bool BackgroundFill::Apply(GLuint framebuffer,
                           int width,
                           int height,
                           const Color& color) {
  // Nothing to draw behind the content.
  if (color.alpha <= 0) {
    return true;
  }

  if (!initialized_) {
    initialized_ = true;
    if (!Initialize()) {
      glDeleteProgram(program_);
      program_ = 0;
    }
  }
  if (program_ == 0 || position_location_ < 0) {
    return false;
  }

  GLSavedState saved(position_location_);
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  glViewport(0, 0, width, height);
  glUseProgram(program_);
  // The content is premultiplied, so the background is too.
  glUniform4f(color_location_, color.red * color.alpha,
              color.green * color.alpha, color.blue * color.alpha, color.alpha);
  // Draw the background only where the content isn't opaque, i.e. behind
  // it: result = background * (1 - content alpha) + content.
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE_MINUS_DST_ALPHA, GL_ONE);
  glBlendEquation(GL_FUNC_ADD);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_STENCIL_TEST);
  glDisable(GL_CULL_FACE);
  glDisable(GL_SCISSOR_TEST);
  glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer_);
  glEnableVertexAttribArray(position_location_);
  glVertexAttribPointer(position_location_, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  return true;
}

}  // namespace flutter
