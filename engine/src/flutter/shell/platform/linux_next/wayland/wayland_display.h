// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_WAYLAND_WAYLAND_DISPLAY_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_WAYLAND_WAYLAND_DISPLAY_H_

#include <sys/types.h>
#include <time.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/linux_next/event_loop.h"
#include "flutter/shell/platform/linux_next/native_display.h"
#include "flutter/shell/platform/linux_next/wayland/wayland_clipboard.h"
#include "flutter/shell/platform/linux_next/wayland/wayland_object.h"
#include "flutter/shell/platform/linux_next/wayland/wayland_output.h"
#include "flutter/shell/platform/linux_next/wayland/wayland_seat.h"

namespace flutter {

// A connection to a Wayland compositor and the globals the embedder uses.
//
// Events for objects on the default queue are dispatched on the event loop
// thread when this is added as a source to the loop.
class WaylandDisplay : public NativeDisplay {
 public:
  // Connects to the compositor specified by the environment. Returns nullptr
  // if unable to connect or the compositor is missing required features.
  //
  // |event_loop| is the loop the display is dispatched from, and must
  // outlive it.
  static std::unique_ptr<WaylandDisplay> Create(EventLoop* event_loop,
                                                FlutterLinuxResult* result);

  ~WaylandDisplay() override;

  // A Wayland global in use.
  struct Protocol {
    // The interface name, e.g. "wp_presentation".
    const char* name;

    // The version bound, which is the lower of the version the compositor
    // supports and the version the embedder supports.
    uint32_t version;
  };

  wl_display* display() const { return display_.get(); }
  wl_compositor* compositor() const { return compositor_.get(); }
  xdg_wm_base* wm_base() const { return wm_base_.get(); }
  wl_shm* shm() const { return shm_.get(); }

  // Optional globals, may be nullptr.
  wl_subcompositor* subcompositor() const { return subcompositor_.get(); }
  zwp_linux_dmabuf_v1* dmabuf() const { return dmabuf_.get(); }
  wp_viewporter* viewporter() const { return viewporter_.get(); }
  wp_fractional_scale_manager_v1* fractional_scale_manager() const {
    return fractional_scale_manager_.get();
  }
  wp_presentation* presentation() const { return presentation_.get(); }
  wp_alpha_modifier_v1* alpha_modifier() const { return alpha_modifier_.get(); }
  wp_fifo_manager_v1* fifo_manager() const { return fifo_manager_.get(); }
  wp_linux_drm_syncobj_manager_v1* syncobj_manager() const {
    return syncobj_manager_.get();
  }
  xdg_wm_dialog_v1* wm_dialog() const { return wm_dialog_.get(); }
  xdg_activation_v1* activation() const { return activation_.get(); }
  zxdg_decoration_manager_v1* decoration_manager() const {
    return decoration_manager_.get();
  }
  xdg_system_bell_v1* system_bell() const { return system_bell_.get(); }

  // The first seat the compositor advertised, or nullptr if it has none.
  WaylandSeat* seat() const { return seat_.get(); }

  // The clipboard of the seat, or nullptr if the compositor doesn't support
  // one.
  WaylandClipboard* clipboard() const override { return clipboard_.get(); }

  // The outputs connected to the compositor, by ID. Outputs that are not
  // ready have not had their properties received yet.
  const std::map<uint32_t, std::unique_ptr<WaylandOutput>>& outputs() const {
    return outputs_;
  }

  // Returns the output with the given ID or object, or nullptr if it has
  // been removed.
  WaylandOutput* GetOutput(uint32_t id) const;
  WaylandOutput* FindOutput(const wl_output* output) const;

  // Converts a timestamp from wp_presentation to nanoseconds on
  // CLOCK_MONOTONIC, the clock the engine and event loop use.
  uint64_t PresentationTimeToMonotonic(uint64_t seconds,
                                       uint32_t nanoseconds) const;

  // The globals bound from the compositor, in the order they were bound.
  const std::vector<Protocol>& protocols() const { return protocols_; }

  // The device the compositor prefers buffers to be allocated on, if it
  // reported one.
  std::optional<dev_t> main_device() const override { return main_device_; }

  // Returns the modifiers the compositor supports for the given DRM
  // |format|. Empty if the format is not supported.
  std::vector<uint64_t> GetModifiers(uint32_t format) const;

  // |NativeDisplay|
  Backend backend() const override { return Backend::kWayland; }

  // |NativeDisplay|
  std::vector<Output> GetOutputs() const override;

  // |NativeDisplay|
  void SetCursor(uint32_t shape) override;

  // |NativeDisplay|
  void RingBell(Window* window) override;

  // |NativeDisplay|
  std::unique_ptr<Window> CreateWindow(DecorationRenderer* decoration_renderer,
                                       Window::Delegate* delegate,
                                       const Window::Params& params) override;

  // |NativeDisplay|
  std::shared_ptr<LinuxPlatformView> CreatePlatformView(
      int64_t id,
      std::function<void()> redraw) override;

  // |EventLoop::Source|
  int GetFd() const override;

  // |EventLoop::Source|
  void Prepare() override;

  // |EventLoop::Source|
  void Dispatch(bool readable) override;

 private:
  WaylandDisplay(WlDisplay display, EventLoop* event_loop);

  // Binds globals and queries buffer formats. Returns false if a required
  // feature is missing.
  FlutterLinuxResult Initialize();

  // Handles a failure of the connection.
  void HandleError();

  // Binds the output global |name|.
  void AddOutput(uint32_t name, uint32_t version);

  static void RegistryGlobal(void* data,
                             wl_registry* registry,
                             uint32_t name,
                             const char* interface,
                             uint32_t version);
  static void RegistryGlobalRemove(void* data,
                                   wl_registry* registry,
                                   uint32_t name);
  static void PresentationClockId(void* data,
                                  wp_presentation* presentation,
                                  uint32_t clock_id);
  static void WmBasePing(void* data, xdg_wm_base* wm_base, uint32_t serial);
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
  static const wp_presentation_listener kPresentationListener;
  static const zwp_linux_dmabuf_v1_listener kDmabufListener;
  static const zwp_linux_dmabuf_feedback_v1_listener kFeedbackListener;

  // An entry in the dmabuf feedback format table.
  struct FormatTableEntry {
    uint32_t format;
    uint32_t padding;
    uint64_t modifier;
  };

  EventLoop* event_loop_;

  // Declared in the reverse of the order they're destroyed in, with the
  // display first so it's disconnected last, and each object before those
  // that use it.
  WlDisplay display_;
  WlRegistry registry_;
  WlCompositor compositor_;
  XdgWmBase wm_base_;
  WlShm shm_;
  WlSubcompositor subcompositor_;
  WpCursorShapeManagerV1 cursor_shape_manager_;
  ZwpPointerGesturesV1 pointer_gestures_;
  ZwpTextInputManagerV3 text_input_manager_;
  XdgWmDialogV1 wm_dialog_;
  ZxdgDecorationManagerV1 decoration_manager_;
  XdgActivationV1 activation_;
  XdgSystemBellV1 system_bell_;
  // Only held until the seat is created in |Initialize|.
  WlSeat wl_seat_;
  std::unique_ptr<WaylandSeat> seat_;
  WlDataDeviceManager data_device_manager_;
  std::unique_ptr<WaylandClipboard> clipboard_;
  ZwpLinuxDmabufV1 dmabuf_;
  WpViewporter viewporter_;
  WpAlphaModifierV1 alpha_modifier_;
  WpPresentation presentation_;
  WpFifoManagerV1 fifo_manager_;
  WpLinuxDrmSyncobjManagerV1 syncobj_manager_;
  WpFractionalScaleManagerV1 fractional_scale_manager_;
  ZxdgOutputManagerV1 xdg_output_manager_;
  std::map<uint32_t, std::unique_ptr<WaylandOutput>> outputs_;
  std::vector<Protocol> protocols_;

  // The clock presentation timestamps are in.
  clockid_t presentation_clock_ = CLOCK_MONOTONIC;

  // Seats other than |seat_|, by registry name.
  std::map<uint32_t, WlSeat> unused_seats_;

  std::optional<dev_t> main_device_;

  // The format table from dmabuf feedback, only kept while it is received.
  std::vector<FormatTableEntry> format_table_;

  // The modifiers the compositor supports for each format.
  std::map<uint32_t, std::vector<uint64_t>> modifiers_;

  // True between preparing to read events and reading or cancelling.
  bool read_prepared_ = false;

  // True once the connection has failed.
  bool failed_ = false;

  FML_DISALLOW_COPY_AND_ASSIGN(WaylandDisplay);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_WAYLAND_WAYLAND_DISPLAY_H_
