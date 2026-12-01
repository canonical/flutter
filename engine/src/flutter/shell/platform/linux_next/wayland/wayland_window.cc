// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/wayland/wayland_window.h"

#include <algorithm>
#include <initializer_list>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/linux_next/render_buffer.h"

namespace flutter {

const xdg_surface_listener WaylandWindow::kXdgSurfaceListener = {
    .configure = XdgSurfaceConfigure,
};

const xdg_toplevel_listener WaylandWindow::kXdgToplevelListener = {
    .configure = XdgToplevelConfigure,
    .close = XdgToplevelClose,
};

std::unique_ptr<WaylandWindow> WaylandWindow::Create(WaylandDisplay* display,
                                                     Delegate* delegate,
                                                     const Params& params) {
  std::unique_ptr<WaylandWindow> window(new WaylandWindow(display, delegate));
  if (!window->Initialize(params)) {
    return nullptr;
  }
  return window;
}

WaylandWindow::WaylandWindow(WaylandDisplay* display, Delegate* delegate)
    : display_(display), delegate_(delegate) {}

WaylandWindow::~WaylandWindow() {
  if (xdg_toplevel_ != nullptr) {
    xdg_toplevel_destroy(xdg_toplevel_);
  }
  if (xdg_surface_ != nullptr) {
    xdg_surface_destroy(xdg_surface_);
  }
  if (surface_ != nullptr) {
    wl_surface_destroy(surface_);
  }
}

bool WaylandWindow::Initialize(const Params& params) {
  width_ = std::max(params.width, 1);
  height_ = std::max(params.height, 1);

  // The objects are created on a private queue until the window is
  // configured, so waiting for the configure doesn't dispatch events for
  // other windows. This may be called from Dart code, which shouldn't be
  // re-entered by events.
  wl_display* wl_display = display_->display();
  wl_event_queue* queue = wl_display_create_queue(wl_display);
  auto create_wrapper = [queue](auto* proxy) {
    auto* wrapper =
        static_cast<decltype(proxy)>(wl_proxy_create_wrapper(proxy));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapper), queue);
    return wrapper;
  };

  wl_compositor* compositor = create_wrapper(display_->compositor());
  surface_ = wl_compositor_create_surface(compositor);
  wl_proxy_wrapper_destroy(compositor);

  // OpenGL renders the bottom row first, so the compositor is asked to flip
  // the buffers vertically rather than doing an extra copy.
  wl_surface_set_buffer_transform(surface_, WL_OUTPUT_TRANSFORM_FLIPPED_180);

  xdg_wm_base* wm_base = create_wrapper(display_->wm_base());
  xdg_surface_ = xdg_wm_base_get_xdg_surface(wm_base, surface_);
  wl_proxy_wrapper_destroy(wm_base);
  xdg_surface_add_listener(xdg_surface_, &kXdgSurfaceListener, this);
  xdg_toplevel_ = xdg_surface_get_toplevel(xdg_surface_);
  xdg_toplevel_add_listener(xdg_toplevel_, &kXdgToplevelListener, this);
  if (!params.application_id.empty()) {
    xdg_toplevel_set_app_id(xdg_toplevel_, params.application_id.c_str());
  }

  // Commit without a buffer to have the compositor configure the window.
  wl_surface_commit(surface_);
  bool failed = false;
  while (!configured_) {
    if (wl_display_roundtrip_queue(wl_display, queue) < 0) {
      FML_LOG(ERROR) << "Failed to configure window";
      failed = true;
      break;
    }
  }

  // Move the objects to the default queue, and handle any events that
  // arrived after the configure.
  for (void* proxy :
       std::initializer_list<void*>{surface_, xdg_surface_, xdg_toplevel_}) {
    wl_proxy_set_queue(static_cast<wl_proxy*>(proxy), nullptr);
  }
  wl_display_dispatch_queue_pending(wl_display, queue);
  wl_event_queue_destroy(queue);

  return !failed;
}

void WaylandWindow::SetTitle(const std::string& title) {
  xdg_toplevel_set_title(xdg_toplevel_, title.c_str());
}

void WaylandWindow::SetOpaque(bool opaque) {
  std::lock_guard<std::mutex> lock(surface_mutex_);
  opaque_ = opaque;
  // Update the region on the next frame.
  opaque_width_ = 0;
  opaque_height_ = 0;
}

void WaylandWindow::Present(RenderBuffer* buffer) {
  std::lock_guard<std::mutex> lock(surface_mutex_);
  // The region is in surface coordinates, so it only changes with the size
  // of the content.
  if (buffer->width() != opaque_width_ || buffer->height() != opaque_height_) {
    opaque_width_ = buffer->width();
    opaque_height_ = buffer->height();
    wl_region* region = nullptr;
    if (opaque_) {
      region = wl_compositor_create_region(display_->compositor());
      wl_region_add(region, 0, 0, opaque_width_, opaque_height_);
    }
    wl_surface_set_opaque_region(surface_, region);
    if (region != nullptr) {
      wl_region_destroy(region);
    }
  }
  wl_surface_attach(surface_, buffer->buffer(), 0, 0);
  wl_surface_damage_buffer(surface_, 0, 0, buffer->width(), buffer->height());
  wl_surface_commit(surface_);
  wl_display_flush(display_->display());
}

void WaylandWindow::XdgSurfaceConfigure(void* data,
                                        xdg_surface* xdg_surface,
                                        uint32_t serial) {
  auto* self = static_cast<WaylandWindow*>(data);
  {
    // The acknowledgement applies on the next commit, which may be on the
    // raster thread.
    std::lock_guard<std::mutex> lock(self->surface_mutex_);
    xdg_surface_ack_configure(xdg_surface, serial);
  }

  // A size of zero means the client chooses the size.
  bool resized = false;
  if (self->pending_width_ > 0 && self->pending_height_ > 0 &&
      (self->pending_width_ != self->width_ ||
       self->pending_height_ != self->height_)) {
    self->width_ = self->pending_width_;
    self->height_ = self->pending_height_;
    resized = true;
  }

  bool first_configure = !self->configured_;
  self->configured_ = true;

  if (resized || first_configure) {
    self->delegate_->OnWindowConfigure();
  }
}

void WaylandWindow::XdgToplevelConfigure(void* data,
                                         xdg_toplevel* xdg_toplevel,
                                         int32_t width,
                                         int32_t height,
                                         wl_array* states) {
  auto* self = static_cast<WaylandWindow*>(data);
  self->pending_width_ = width;
  self->pending_height_ = height;
}

void WaylandWindow::XdgToplevelClose(void* data, xdg_toplevel* xdg_toplevel) {
  static_cast<WaylandWindow*>(data)->delegate_->OnWindowClose();
}

}  // namespace flutter
