// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_FLUTTER_LINUX_APPLICATION_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_FLUTTER_LINUX_APPLICATION_H_

#include <memory>
#include <string>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/linux_next/atspi/atspi_application.h"
#include "flutter/shell/platform/linux_next/desktop_settings.h"
#include "flutter/shell/platform/linux_next/event_loop.h"
#include "flutter/shell/platform/linux_next/gpu_device.h"
#include "flutter/shell/platform/linux_next/native_display.h"
#include "flutter/shell/platform/linux_next/public/flutter_linux_result.h"
#include "flutter/shell/platform/linux_next/vulkan_device.h"

namespace flutter {

// The platform resources shared by all engines in a process: the event loop,
// the connection to the display server (Wayland or X11) and the GPU.
//
// The application must be created, run and destroyed on the same thread,
// which becomes the platform thread for all engines. It must outlive all
// engines.
class DecorationRenderer;

class FlutterLinuxApplication {
 public:
  // Connects to the display server and opens the GPU it uses. Returns
  // nullptr on failure. Sets |result| to the result.
  static std::unique_ptr<FlutterLinuxApplication> Create(
      FlutterLinuxResult* result);

  ~FlutterLinuxApplication();

  EventLoop* event_loop() const { return event_loop_.get(); }
  NativeDisplay* display() const { return display_.get(); }
  GpuDevice* gpu() const { return gpu_.get(); }

  // The Vulkan device engines render with, created on first use if
  // FLUTTER_LINUX_RENDERER=vulkan. Returns nullptr if engines render with
  // OpenGL. Must be called on the platform thread.
  VulkanDevice* vulkan();

  // Exposes the application to assistive technologies.
  AtspiApplication* atspi() const { return atspi_.get(); }

  // The user's desktop preferences.
  DesktopSettings* settings() const { return settings_.get(); }

  // Draws window decorations, created on first use. Returns nullptr if
  // decorations can't be drawn, or are drawn by the display server (X11).
  // Must be called on the platform thread.
  DecorationRenderer* decoration_renderer();

  // Processes events until Quit is called or the connection to the
  // compositor is lost.
  void Run();

  // Causes Run to return. May be called from any thread.
  void Quit();

  // The ID used to match windows to the application's desktop file.
  const std::string& application_id() const { return application_id_; }
  void SetApplicationId(const std::string& application_id) {
    application_id_ = application_id;
    atspi_->set_name(application_id);
  }

  // The number of views shown by all engines.
  size_t view_count() const { return view_count_; }

  // Called by engines when a view is created or destroyed.
  void OnViewAdded() { view_count_++; }
  void OnViewRemoved() { view_count_--; }

 private:
  FlutterLinuxApplication() = default;

  FlutterLinuxResult Initialize();

  std::unique_ptr<EventLoop> event_loop_;
  std::unique_ptr<NativeDisplay> display_;
  std::unique_ptr<GpuDevice> gpu_;
  std::unique_ptr<VulkanDevice> vulkan_;
  bool vulkan_created_ = false;
  std::unique_ptr<AtspiApplication> atspi_;
  std::unique_ptr<DesktopSettings> settings_;
  std::unique_ptr<DecorationRenderer> decoration_renderer_;
  bool decoration_renderer_created_ = false;
  size_t view_count_ = 0;
  std::string application_id_;

  FML_DISALLOW_COPY_AND_ASSIGN(FlutterLinuxApplication);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_FLUTTER_LINUX_APPLICATION_H_
