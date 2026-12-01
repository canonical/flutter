// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_FLUTTER_LINUX_VIEW_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_FLUTTER_LINUX_VIEW_H_

#include <memory>
#include <mutex>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/linux_next/background_fill.h"
#include "flutter/shell/platform/linux_next/window.h"

namespace flutter {

class FlutterLinuxEngine;

// A window that shows the output of an engine for one of its views.
//
// Must be used on the platform thread, except where noted.
class FlutterLinuxView : public Window::Delegate {
 public:
  // Creates a view of |engine| with |view_id|, in a window created with
  // |params|. |engine| must outlive the view. Returns nullptr on failure.
  //
  // Views are normally created with FlutterLinuxEngine::CreateView, which
  // registers them with the engine.
  static std::unique_ptr<FlutterLinuxView> Create(FlutterLinuxEngine* engine,
                                                  FlutterViewId view_id,
                                                  const Window::Params& params);

  ~FlutterLinuxView() override;

  FlutterViewId view_id() const { return view_id_; }

  FlutterLinuxEngine* engine() const { return engine_; }

  Window* window() const { return window_.get(); }

  // The current size and scale of the view.
  FlutterWindowMetricsEvent GetWindowMetrics() const;

  // Tells the engine the current size and scale of the view.
  void SendWindowMetrics();

  // The color drawn behind Flutter's content, which is opaque black unless
  // changed. May be called from any thread.
  Color background_color() const;

  // Sets the color drawn behind Flutter's content. A color that isn't opaque
  // shows what is behind the window, if the display server supports it.
  void SetBackgroundColor(const Color& color);

  // Shows a frame rendered by the engine. Called on the raster thread with
  // the render context current.
  void PresentBuffer(RenderBuffer* buffer);

  // |Window::Delegate|
  void OnWindowConfigure() override;

  // |Window::Delegate|
  void OnWindowClose() override;

 private:
  FlutterLinuxView(FlutterLinuxEngine* engine, FlutterViewId view_id);

  FlutterLinuxEngine* engine_;
  FlutterViewId view_id_;
  std::unique_ptr<Window> window_;

  // Read on the raster thread when frames are presented.
  mutable std::mutex background_color_mutex_;
  Color background_color_ = {.red = 0, .green = 0, .blue = 0, .alpha = 1};

  // Tasks posted to the platform thread hold a weak reference to this, so
  // they don't run after the view is destroyed.
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);

  FML_DISALLOW_COPY_AND_ASSIGN(FlutterLinuxView);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_FLUTTER_LINUX_VIEW_H_
