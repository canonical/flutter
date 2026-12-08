// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_TESTING_MOCK_EGL_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_TESTING_MOCK_EGL_H_

#include <EGL/egl.h>
#include <GLES2/gl2.h>

#include <cstdint>

#include "gmock/gmock.h"

namespace flutter::testing {

// Replaces the EGL and OpenGL ES functions the embedder calls while an
// instance exists. Only one instance may exist at a time.
//
// By default it behaves like a minimal driver: each created context gets a
// unique handle and eglMakeCurrent updates the current display, surfaces and
// context.
//
// The functions are defined in the test executable, so it can't be linked
// into tests that need a real GPU.
class MockEGL {
 public:
  MockEGL();
  ~MockEGL();

  MOCK_METHOD(EGLBoolean, eglBindAPI, (EGLenum api));
  MOCK_METHOD(EGLContext,
              eglCreateContext,
              (EGLDisplay display,
               EGLConfig config,
               EGLContext share_context,
               const EGLint* attrib_list));
  MOCK_METHOD(EGLBoolean,
              eglDestroyContext,
              (EGLDisplay display, EGLContext context));
  MOCK_METHOD(EGLContext, eglGetCurrentContext, ());
  MOCK_METHOD(EGLDisplay, eglGetCurrentDisplay, ());
  MOCK_METHOD(EGLSurface, eglGetCurrentSurface, (EGLint readdraw));
  MOCK_METHOD(EGLint, eglGetError, ());
  MOCK_METHOD(EGLBoolean,
              eglMakeCurrent,
              (EGLDisplay display,
               EGLSurface draw,
               EGLSurface read,
               EGLContext context));
  MOCK_METHOD(const GLubyte*, glGetString, (GLenum name));

 private:
  EGLDisplay current_display_ = EGL_NO_DISPLAY;
  EGLSurface current_draw_ = EGL_NO_SURFACE;
  EGLSurface current_read_ = EGL_NO_SURFACE;
  EGLContext current_context_ = EGL_NO_CONTEXT;
  uintptr_t next_context_ = 1;
};

}  // namespace flutter::testing

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_TESTING_MOCK_EGL_H_
