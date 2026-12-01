// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_WAYLAND_WAYLAND_DISPLAY_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_WAYLAND_WAYLAND_DISPLAY_H_

#include <sys/types.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/linux_next/event_loop.h"
#include "flutter/shell/platform/linux_next/public/flutter_linux_result.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/wayland-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/xdg-shell-client-protocol.h"
#include "flutter/shell/platform/linux_next/window.h"

// Uses the core protocol, so is included after it.
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/linux-dmabuf-v1-client-protocol.h"

namespace flutter {

// A connection to a Wayland compositor.
//
// Events from the compositor are dispatched by |event_loop|, which must
// outlive this object.
class WaylandDisplay : public EventLoop::Source {
 public:
  // Connects to the compositor. Returns nullptr if there is no compositor or
  // it doesn't support the required protocols. Sets |result| to the result.
  static std::unique_ptr<WaylandDisplay> Create(EventLoop* event_loop,
                                                FlutterLinuxResult* result);

  ~WaylandDisplay() override;

  wl_display* display() const { return display_; }
  wl_compositor* compositor() const { return compositor_; }
  wl_shm* shm() const { return shm_; }
  xdg_wm_base* wm_base() const { return wm_base_; }

  // The dmabuf interface, or nullptr if the compositor doesn't support
  // sharing buffers as dmabufs.
  zwp_linux_dmabuf_v1* dmabuf() const { return dmabuf_; }

  // The device the compositor prefers buffers to be allocated on, if known.
  std::optional<dev_t> main_device() const { return main_device_; }

  // Returns the modifiers the compositor supports for dmabufs of |format|, a
  // DRM fourcc. Empty if the format isn't supported.
  std::vector<uint64_t> GetModifiers(uint32_t format) const;

  // Creates a top-level window. |delegate| must outlive the window.
  std::unique_ptr<Window> CreateWindow(Window::Delegate* delegate,
                                       const Window::Params& params);

  // Sets |callback| to be called if the connection to the compositor is lost.
  void SetErrorCallback(std::function<void()> callback) {
    error_callback_ = std::move(callback);
  }

  // |EventLoop::Source|
  int GetFd() const override;

  // |EventLoop::Source|
  void Prepare() override;

  // |EventLoop::Source|
  void Dispatch(bool readable) override;

 private:
  WaylandDisplay(wl_display* display, EventLoop* event_loop);

  FlutterLinuxResult Initialize();

  // Stops processing events after a protocol or connection error.
  void HandleError();

  static void RegistryGlobal(void* data,
                             wl_registry* registry,
                             uint32_t name,
                             const char* interface,
                             uint32_t version);
  static void RegistryGlobalRemove(void* data,
                                   wl_registry* registry,
                                   uint32_t name);
  static void WmBasePing(void* data, xdg_wm_base* wm_base, uint32_t serial);

  // Records that the compositor supports dmabufs of |format| with |modifier|.
  void AddModifier(uint32_t format, uint64_t modifier);

  static void DmabufFormat(void* data,
                           zwp_linux_dmabuf_v1* dmabuf,
                           uint32_t format);
  static void DmabufModifier(void* data,
                             zwp_linux_dmabuf_v1* dmabuf,
                             uint32_t format,
                             uint32_t modifier_hi,
                             uint32_t modifier_lo);
  static void FeedbackDone(void* data, zwp_linux_dmabuf_feedback_v1* feedback);
  static void FeedbackFormatTable(void* data,
                                  zwp_linux_dmabuf_feedback_v1* feedback,
                                  int32_t fd,
                                  uint32_t size);
  static void FeedbackMainDevice(void* data,
                                 zwp_linux_dmabuf_feedback_v1* feedback,
                                 wl_array* device);
  static void FeedbackTrancheDone(void* data,
                                  zwp_linux_dmabuf_feedback_v1* feedback);
  static void FeedbackTrancheTargetDevice(
      void* data,
      zwp_linux_dmabuf_feedback_v1* feedback,
      wl_array* device);
  static void FeedbackTrancheFormats(void* data,
                                     zwp_linux_dmabuf_feedback_v1* feedback,
                                     wl_array* indices);
  static void FeedbackTrancheFlags(void* data,
                                   zwp_linux_dmabuf_feedback_v1* feedback,
                                   uint32_t flags);

  static const wl_registry_listener kRegistryListener;
  static const xdg_wm_base_listener kWmBaseListener;
  static const zwp_linux_dmabuf_v1_listener kDmabufListener;
  static const zwp_linux_dmabuf_feedback_v1_listener kFeedbackListener;

  // An entry in the dmabuf feedback format table.
  struct FormatTableEntry {
    uint32_t format;
    uint32_t padding;
    uint64_t modifier;
  };

  wl_display* display_;
  EventLoop* event_loop_;
  wl_registry* registry_ = nullptr;
  wl_compositor* compositor_ = nullptr;
  wl_shm* shm_ = nullptr;
  xdg_wm_base* wm_base_ = nullptr;
  zwp_linux_dmabuf_v1* dmabuf_ = nullptr;

  std::optional<dev_t> main_device_;

  // The format table from dmabuf feedback, only kept while it is received.
  std::vector<FormatTableEntry> format_table_;

  // The modifiers the compositor supports for each format.
  std::map<uint32_t, std::vector<uint64_t>> modifiers_;

  // True between preparing to read events and reading or cancelling.
  bool read_prepared_ = false;

  // True once the connection has failed.
  bool failed_ = false;

  std::function<void()> error_callback_;

  FML_DISALLOW_COPY_AND_ASSIGN(WaylandDisplay);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_WAYLAND_WAYLAND_DISPLAY_H_
