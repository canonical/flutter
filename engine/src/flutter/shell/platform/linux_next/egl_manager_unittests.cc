// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/egl_manager.h"

#include <EGL/eglext.h>

#include "flutter/shell/platform/linux_next/testing/mock_egl.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter::testing {

namespace {

using ::testing::_;
using ::testing::InSequence;
using ::testing::NiceMock;
using ::testing::Return;

const EGLDisplay kDisplay = reinterpret_cast<EGLDisplay>(0x1234);

// Matches an attribute list that requests OpenGL ES |major_version|.
MATCHER_P(RequestsGlesVersion, major_version, "") {
  for (const EGLint* attribute = arg; *attribute != EGL_NONE; attribute += 2) {
    if (attribute[0] == EGL_CONTEXT_MAJOR_VERSION) {
      return attribute[1] == major_version;
    }
  }
  return false;
}

const GLubyte* GLString(const char* value) {
  return reinterpret_cast<const GLubyte*>(value);
}

}  // namespace

TEST(EGLManagerTest, CreatesResourceContextSharedWithRenderContext) {
  NiceMock<MockEGL> egl;
  EGLContext render_context = reinterpret_cast<EGLContext>(1);
  EGLContext resource_context = reinterpret_cast<EGLContext>(2);
  EXPECT_CALL(egl, eglBindAPI(EGL_OPENGL_ES_API));
  {
    InSequence sequence;
    EXPECT_CALL(egl, eglCreateContext(kDisplay, EGL_NO_CONFIG_KHR,
                                      EGL_NO_CONTEXT, RequestsGlesVersion(3)))
        .WillOnce(Return(render_context));
    EXPECT_CALL(egl, eglCreateContext(kDisplay, EGL_NO_CONFIG_KHR,
                                      render_context, RequestsGlesVersion(3)))
        .WillOnce(Return(resource_context));
  }

  auto manager = EGLManager::Create(kDisplay);
  ASSERT_NE(manager, nullptr);

  EXPECT_CALL(egl, eglDestroyContext(kDisplay, resource_context));
  EXPECT_CALL(egl, eglDestroyContext(kDisplay, render_context));
  manager.reset();
}

TEST(EGLManagerTest, FallsBackToGles2) {
  NiceMock<MockEGL> egl;
  EXPECT_CALL(egl, eglCreateContext(_, _, _, RequestsGlesVersion(3)))
      .Times(2)
      .WillRepeatedly(Return(EGL_NO_CONTEXT));
  EXPECT_CALL(egl, eglCreateContext(_, _, _, RequestsGlesVersion(2)))
      .Times(2)
      .WillOnce(Return(reinterpret_cast<EGLContext>(1)))
      .WillOnce(Return(reinterpret_cast<EGLContext>(2)));

  EXPECT_NE(EGLManager::Create(kDisplay), nullptr);
}

TEST(EGLManagerTest, FailsIfBindAPIFails) {
  NiceMock<MockEGL> egl;
  EXPECT_CALL(egl, eglBindAPI).WillOnce(Return(EGL_FALSE));
  EXPECT_CALL(egl, eglCreateContext).Times(0);

  EXPECT_EQ(EGLManager::Create(kDisplay), nullptr);
}

TEST(EGLManagerTest, FailsIfNoGlesVersionSupported) {
  NiceMock<MockEGL> egl;
  EXPECT_CALL(egl, eglCreateContext)
      .Times(2)
      .WillRepeatedly(Return(EGL_NO_CONTEXT));
  EXPECT_CALL(egl, eglDestroyContext).Times(0);

  EXPECT_EQ(EGLManager::Create(kDisplay), nullptr);
}

TEST(EGLManagerTest, DestroysRenderContextIfResourceContextFails) {
  NiceMock<MockEGL> egl;
  EGLContext render_context = reinterpret_cast<EGLContext>(1);
  EXPECT_CALL(egl, eglCreateContext(_, _, EGL_NO_CONTEXT, _))
      .WillOnce(Return(render_context));
  EXPECT_CALL(egl, eglCreateContext(_, _, render_context, _))
      .WillRepeatedly(Return(EGL_NO_CONTEXT));
  EXPECT_CALL(egl, eglDestroyContext(kDisplay, render_context));

  EXPECT_EQ(EGLManager::Create(kDisplay), nullptr);
}

TEST(EGLManagerTest, QueriesGLStringsWithRenderContext) {
  NiceMock<MockEGL> egl;
  EGLContext render_context = reinterpret_cast<EGLContext>(1);
  EXPECT_CALL(egl, glGetString(GL_VENDOR)).WillOnce([&] {
    EXPECT_EQ(egl.eglGetCurrentContext(), render_context);
    return GLString("Test Vendor");
  });
  EXPECT_CALL(egl, glGetString(GL_RENDERER))
      .WillOnce(Return(GLString("Test Renderer")));
  EXPECT_CALL(egl, glGetString(GL_VERSION))
      .WillOnce(Return(GLString("OpenGL ES 3.2 Test")));
  EXPECT_CALL(egl, glGetString(GL_EXTENSIONS))
      .WillOnce(Return(GLString(
          "GL_EXT_foo GL_EXT_read_format_bgra GL_OES_EGL_image_external")));

  auto manager = EGLManager::Create(kDisplay);
  ASSERT_NE(manager, nullptr);
  EXPECT_EQ(manager->gl_vendor(), "Test Vendor");
  EXPECT_EQ(manager->gl_renderer(), "Test Renderer");
  EXPECT_EQ(manager->gl_version(), "OpenGL ES 3.2 Test");
  EXPECT_TRUE(manager->supports_read_bgra());
  EXPECT_TRUE(manager->supports_external_textures());
  EXPECT_TRUE(manager->supports_unpack_row_length());
  // The context is released so the raster thread can make it current.
  EXPECT_EQ(egl.eglGetCurrentContext(), EGL_NO_CONTEXT);
}

TEST(EGLManagerTest, ReadBGRARequiresExactExtension) {
  NiceMock<MockEGL> egl;
  ON_CALL(egl, glGetString(GL_EXTENSIONS))
      .WillByDefault(Return(GLString("GL_EXT_read_format_bgra_foo")));

  auto manager = EGLManager::Create(kDisplay);
  ASSERT_NE(manager, nullptr);
  EXPECT_FALSE(manager->supports_read_bgra());
}

TEST(EGLManagerTest, HandlesMissingGLStrings) {
  NiceMock<MockEGL> egl;

  auto manager = EGLManager::Create(kDisplay);
  ASSERT_NE(manager, nullptr);
  EXPECT_EQ(manager->gl_vendor(), "");
  EXPECT_EQ(manager->gl_renderer(), "");
  EXPECT_EQ(manager->gl_version(), "");
  EXPECT_FALSE(manager->supports_read_bgra());
  EXPECT_FALSE(manager->supports_external_textures());
  EXPECT_FALSE(manager->supports_unpack_row_length());
}

TEST(EGLManagerTest, UnpackRowLengthOnGles2RequiresExtension) {
  NiceMock<MockEGL> egl;
  ON_CALL(egl, glGetString(GL_VERSION))
      .WillByDefault(Return(GLString("OpenGL ES 2.0 Test")));
  ON_CALL(egl, glGetString(GL_EXTENSIONS))
      .WillByDefault(Return(GLString("GL_EXT_unpack_subimage")));

  auto manager = EGLManager::Create(kDisplay);
  ASSERT_NE(manager, nullptr);
  EXPECT_TRUE(manager->supports_unpack_row_length());
}

TEST(EGLManagerTest, QueryingGLStringsRestoresCurrentContext) {
  NiceMock<MockEGL> egl;
  EGLDisplay other_display = reinterpret_cast<EGLDisplay>(0x5678);
  EGLSurface draw = reinterpret_cast<EGLSurface>(0x10);
  EGLSurface read = reinterpret_cast<EGLSurface>(0x20);
  EGLContext other_context = reinterpret_cast<EGLContext>(0x99);
  egl.eglMakeCurrent(other_display, draw, read, other_context);

  auto manager = EGLManager::Create(kDisplay);
  ASSERT_NE(manager, nullptr);
  EXPECT_EQ(egl.eglGetCurrentDisplay(), other_display);
  EXPECT_EQ(egl.eglGetCurrentSurface(EGL_DRAW), draw);
  EXPECT_EQ(egl.eglGetCurrentSurface(EGL_READ), read);
  EXPECT_EQ(egl.eglGetCurrentContext(), other_context);
}

TEST(EGLManagerTest, MakeCurrent) {
  NiceMock<MockEGL> egl;
  auto manager = EGLManager::Create(kDisplay);
  ASSERT_NE(manager, nullptr);
  EXPECT_FALSE(manager->IsRenderContextCurrent());

  EXPECT_TRUE(manager->MakeRenderContextCurrent());
  EXPECT_TRUE(manager->IsRenderContextCurrent());

  EXPECT_TRUE(manager->IsContextCurrent());

  EXPECT_TRUE(manager->MakeResourceContextCurrent());
  EXPECT_NE(egl.eglGetCurrentContext(), EGL_NO_CONTEXT);
  EXPECT_FALSE(manager->IsRenderContextCurrent());
  EXPECT_TRUE(manager->IsContextCurrent());

  EXPECT_TRUE(manager->ClearCurrent());
  EXPECT_EQ(egl.eglGetCurrentContext(), EGL_NO_CONTEXT);
  EXPECT_FALSE(manager->IsContextCurrent());
}

TEST(EGLManagerTest, MakeCurrentReportsFailure) {
  NiceMock<MockEGL> egl;
  auto manager = EGLManager::Create(kDisplay);
  ASSERT_NE(manager, nullptr);

  EXPECT_CALL(egl, eglMakeCurrent).WillRepeatedly(Return(EGL_FALSE));
  EXPECT_FALSE(manager->MakeRenderContextCurrent());
  EXPECT_FALSE(manager->MakeResourceContextCurrent());
  EXPECT_FALSE(manager->ClearCurrent());
}

TEST(EGLManagerTest, DestructorReleasesOwnCurrentContext) {
  NiceMock<MockEGL> egl;
  auto manager = EGLManager::Create(kDisplay);
  ASSERT_NE(manager, nullptr);
  ASSERT_TRUE(manager->MakeResourceContextCurrent());

  {
    InSequence sequence;
    EXPECT_CALL(egl, eglMakeCurrent(kDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE,
                                    EGL_NO_CONTEXT));
    EXPECT_CALL(egl, eglDestroyContext).Times(2);
  }
  manager.reset();
}

TEST(EGLManagerTest, DestructorLeavesOtherCurrentContext) {
  NiceMock<MockEGL> egl;
  auto manager = EGLManager::Create(kDisplay);
  ASSERT_NE(manager, nullptr);
  EGLContext other_context = reinterpret_cast<EGLContext>(0x99);
  egl.eglMakeCurrent(kDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, other_context);

  EXPECT_CALL(egl, eglMakeCurrent).Times(0);
  manager.reset();
  EXPECT_EQ(egl.eglGetCurrentContext(), other_context);
}

}  // namespace flutter::testing
