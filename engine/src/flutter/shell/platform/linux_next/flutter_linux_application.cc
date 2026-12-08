// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/flutter_linux_application.h"

#include <cstdlib>
#include <cstring>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/linux_next/wayland/decoration_renderer.h"
#include "flutter/shell/platform/linux_next/wayland/wayland_display.h"

namespace flutter {

std::unique_ptr<FlutterLinuxApplication> FlutterLinuxApplication::Create(
    FlutterLinuxResult* result) {
  std::unique_ptr<FlutterLinuxApplication> application(
      new FlutterLinuxApplication());
  *result = application->Initialize();
  if (*result != kFlutterLinuxResultSuccess) {
    return nullptr;
  }
  return application;
}

FlutterLinuxApplication::~FlutterLinuxApplication() {
  decoration_renderer_.reset();
  settings_.reset();
  atspi_.reset();
  vulkan_.reset();
  gpu_.reset();
  if (display_) {
    event_loop_->RemoveSource(display_.get());
    display_.reset();
  }
  event_loop_.reset();
}

FlutterLinuxResult FlutterLinuxApplication::Initialize() {
  event_loop_ = std::make_unique<EventLoop>();

  FlutterLinuxResult result;
  display_ = NativeDisplay::Create(event_loop_.get(), &result);
  if (!display_) {
    return result;
  }
  display_->SetErrorCallback([this]() { Quit(); });
  event_loop_->AddSource(display_.get());

  // Render on the same GPU as the display server, so buffers can be shared.
  gpu_ = GpuDevice::Create(display_->main_device());
  if (!gpu_) {
    return kFlutterLinuxResultNoGpu;
  }

  atspi_ = std::make_unique<AtspiApplication>(event_loop_.get());
  atspi_->Start();

  settings_ = std::make_unique<DesktopSettings>(event_loop_.get());
  settings_->Start();
  return kFlutterLinuxResultSuccess;
}

VulkanDevice* FlutterLinuxApplication::vulkan() {
  if (!vulkan_created_) {
    vulkan_created_ = true;
    const char* renderer = getenv("FLUTTER_LINUX_RENDERER");
    if (renderer != nullptr && strcmp(renderer, "vulkan") != 0 &&
        strcmp(renderer, "opengl") != 0) {
      FML_LOG(WARNING) << "Unknown FLUTTER_LINUX_RENDERER '" << renderer
                       << "', expected 'opengl' or 'vulkan'";
    }
    if (renderer != nullptr && strcmp(renderer, "vulkan") == 0) {
      vulkan_ = VulkanDevice::Create(gpu_.get());
      if (!vulkan_) {
        FML_LOG(WARNING) << "Vulkan is unavailable, rendering with OpenGL";
      }
    }
  }
  return vulkan_.get();
}

DecorationRenderer* FlutterLinuxApplication::decoration_renderer() {
  if (!decoration_renderer_created_) {
    decoration_renderer_created_ = true;
    if (display_->backend() != NativeDisplay::Backend::kWayland) {
      // The window manager draws decorations, or there are none.
      return nullptr;
    }
    decoration_renderer_ = DecorationRenderer::Create(
        gpu_.get(), static_cast<WaylandDisplay*>(display_.get()));
    if (!decoration_renderer_) {
      FML_LOG(ERROR) << "Failed to create window decoration renderer";
    }
  }
  return decoration_renderer_.get();
}

void FlutterLinuxApplication::Run() {
  event_loop_->Run();
}

void FlutterLinuxApplication::Quit() {
  event_loop_->Quit();
}

}  // namespace flutter
