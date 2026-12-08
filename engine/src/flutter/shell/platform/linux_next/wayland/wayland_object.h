// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_WAYLAND_WAYLAND_OBJECT_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_WAYLAND_WAYLAND_OBJECT_H_

#include <memory>

#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/wayland-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/xdg-shell-client-protocol.h"

// Use the core protocol, so are included after it.
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/alpha-modifier-v1-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/cursor-shape-v1-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/fifo-v1-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/fractional-scale-v1-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/linux-dmabuf-v1-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/linux-drm-syncobj-v1-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/pointer-gestures-unstable-v1-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/presentation-time-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/text-input-unstable-v3-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/viewporter-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/xdg-activation-v1-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/xdg-decoration-unstable-v1-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/xdg-dialog-v1-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/xdg-output-unstable-v1-client-protocol.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/xdg-system-bell-v1-client-protocol.h"

namespace flutter {

// Destroys Wayland objects with |Function|.
template <auto Function>
struct WaylandDestroyFunction {
  template <typename T>
  void operator()(T* object) const {
    Function(object);
  }
};

// The function that destroys each type of Wayland object.
template <typename T>
struct WaylandDeleter;
template <>
struct WaylandDeleter<wl_display>
    : WaylandDestroyFunction<wl_display_disconnect> {};
template <>
struct WaylandDeleter<wl_event_queue>
    : WaylandDestroyFunction<wl_event_queue_destroy> {};
template <>
struct WaylandDeleter<wl_registry>
    : WaylandDestroyFunction<wl_registry_destroy> {};
template <>
struct WaylandDeleter<wl_compositor>
    : WaylandDestroyFunction<wl_compositor_destroy> {};
template <>
struct WaylandDeleter<wl_subcompositor>
    : WaylandDestroyFunction<wl_subcompositor_destroy> {};
template <>
struct WaylandDeleter<wl_shm> : WaylandDestroyFunction<wl_shm_destroy> {};
template <>
struct WaylandDeleter<wl_shm_pool>
    : WaylandDestroyFunction<wl_shm_pool_destroy> {};
template <>
struct WaylandDeleter<wl_buffer> : WaylandDestroyFunction<wl_buffer_destroy> {};
template <>
struct WaylandDeleter<wl_region> : WaylandDestroyFunction<wl_region_destroy> {};
template <>
struct WaylandDeleter<wl_output> {
  void operator()(wl_output* output) const {
    // Releasing tells the compositor the object is no longer used, but is
    // only supported from version 3.
    if (wl_output_get_version(output) >= WL_OUTPUT_RELEASE_SINCE_VERSION) {
      wl_output_release(output);
    } else {
      wl_output_destroy(output);
    }
  }
};
template <>
struct WaylandDeleter<wl_seat> {
  void operator()(wl_seat* seat) const {
    if (wl_seat_get_version(seat) >= WL_SEAT_RELEASE_SINCE_VERSION) {
      wl_seat_release(seat);
    } else {
      wl_seat_destroy(seat);
    }
  }
};
template <>
struct WaylandDeleter<wl_pointer> {
  void operator()(wl_pointer* pointer) const {
    if (wl_pointer_get_version(pointer) >= WL_POINTER_RELEASE_SINCE_VERSION) {
      wl_pointer_release(pointer);
    } else {
      wl_pointer_destroy(pointer);
    }
  }
};
template <>
struct WaylandDeleter<wl_keyboard> {
  void operator()(wl_keyboard* keyboard) const {
    if (wl_keyboard_get_version(keyboard) >=
        WL_KEYBOARD_RELEASE_SINCE_VERSION) {
      wl_keyboard_release(keyboard);
    } else {
      wl_keyboard_destroy(keyboard);
    }
  }
};
template <>
struct WaylandDeleter<wl_touch> {
  void operator()(wl_touch* touch) const {
    if (wl_touch_get_version(touch) >= WL_TOUCH_RELEASE_SINCE_VERSION) {
      wl_touch_release(touch);
    } else {
      wl_touch_destroy(touch);
    }
  }
};
template <>
struct WaylandDeleter<wl_data_device_manager>
    : WaylandDestroyFunction<wl_data_device_manager_destroy> {};
template <>
struct WaylandDeleter<wl_data_device> {
  void operator()(wl_data_device* device) const {
    if (wl_data_device_get_version(device) >=
        WL_DATA_DEVICE_RELEASE_SINCE_VERSION) {
      wl_data_device_release(device);
    } else {
      wl_data_device_destroy(device);
    }
  }
};
template <>
struct WaylandDeleter<wl_data_source>
    : WaylandDestroyFunction<wl_data_source_destroy> {};
template <>
struct WaylandDeleter<wl_surface> : WaylandDestroyFunction<wl_surface_destroy> {
};
template <>
struct WaylandDeleter<wl_subsurface>
    : WaylandDestroyFunction<wl_subsurface_destroy> {};
template <>
struct WaylandDeleter<xdg_wm_base>
    : WaylandDestroyFunction<xdg_wm_base_destroy> {};
template <>
struct WaylandDeleter<xdg_positioner>
    : WaylandDestroyFunction<xdg_positioner_destroy> {};
template <>
struct WaylandDeleter<xdg_surface>
    : WaylandDestroyFunction<xdg_surface_destroy> {};
template <>
struct WaylandDeleter<xdg_toplevel>
    : WaylandDestroyFunction<xdg_toplevel_destroy> {};
template <>
struct WaylandDeleter<xdg_popup> : WaylandDestroyFunction<xdg_popup_destroy> {};
template <>
struct WaylandDeleter<xdg_wm_dialog_v1>
    : WaylandDestroyFunction<xdg_wm_dialog_v1_destroy> {};
template <>
struct WaylandDeleter<xdg_dialog_v1>
    : WaylandDestroyFunction<xdg_dialog_v1_destroy> {};
template <>
struct WaylandDeleter<xdg_activation_v1>
    : WaylandDestroyFunction<xdg_activation_v1_destroy> {};
template <>
struct WaylandDeleter<xdg_activation_token_v1>
    : WaylandDestroyFunction<xdg_activation_token_v1_destroy> {};
template <>
struct WaylandDeleter<xdg_system_bell_v1>
    : WaylandDestroyFunction<xdg_system_bell_v1_destroy> {};
template <>
struct WaylandDeleter<zxdg_decoration_manager_v1>
    : WaylandDestroyFunction<zxdg_decoration_manager_v1_destroy> {};
template <>
struct WaylandDeleter<zxdg_toplevel_decoration_v1>
    : WaylandDestroyFunction<zxdg_toplevel_decoration_v1_destroy> {};
template <>
struct WaylandDeleter<zxdg_output_manager_v1>
    : WaylandDestroyFunction<zxdg_output_manager_v1_destroy> {};
template <>
struct WaylandDeleter<zxdg_output_v1>
    : WaylandDestroyFunction<zxdg_output_v1_destroy> {};
template <>
struct WaylandDeleter<zwp_linux_dmabuf_v1>
    : WaylandDestroyFunction<zwp_linux_dmabuf_v1_destroy> {};
template <>
struct WaylandDeleter<zwp_linux_dmabuf_feedback_v1>
    : WaylandDestroyFunction<zwp_linux_dmabuf_feedback_v1_destroy> {};
template <>
struct WaylandDeleter<zwp_linux_buffer_params_v1>
    : WaylandDestroyFunction<zwp_linux_buffer_params_v1_destroy> {};
template <>
struct WaylandDeleter<wp_linux_drm_syncobj_manager_v1>
    : WaylandDestroyFunction<wp_linux_drm_syncobj_manager_v1_destroy> {};
template <>
struct WaylandDeleter<wp_linux_drm_syncobj_surface_v1>
    : WaylandDestroyFunction<wp_linux_drm_syncobj_surface_v1_destroy> {};
template <>
struct WaylandDeleter<wp_linux_drm_syncobj_timeline_v1>
    : WaylandDestroyFunction<wp_linux_drm_syncobj_timeline_v1_destroy> {};
template <>
struct WaylandDeleter<wp_viewporter>
    : WaylandDestroyFunction<wp_viewporter_destroy> {};
template <>
struct WaylandDeleter<wp_viewport>
    : WaylandDestroyFunction<wp_viewport_destroy> {};
template <>
struct WaylandDeleter<wp_fractional_scale_manager_v1>
    : WaylandDestroyFunction<wp_fractional_scale_manager_v1_destroy> {};
template <>
struct WaylandDeleter<wp_fractional_scale_v1>
    : WaylandDestroyFunction<wp_fractional_scale_v1_destroy> {};
template <>
struct WaylandDeleter<wp_presentation>
    : WaylandDestroyFunction<wp_presentation_destroy> {};
template <>
struct WaylandDeleter<wp_alpha_modifier_v1>
    : WaylandDestroyFunction<wp_alpha_modifier_v1_destroy> {};
template <>
struct WaylandDeleter<wp_alpha_modifier_surface_v1>
    : WaylandDestroyFunction<wp_alpha_modifier_surface_v1_destroy> {};
template <>
struct WaylandDeleter<wp_fifo_manager_v1>
    : WaylandDestroyFunction<wp_fifo_manager_v1_destroy> {};
template <>
struct WaylandDeleter<wp_fifo_v1> : WaylandDestroyFunction<wp_fifo_v1_destroy> {
};
template <>
struct WaylandDeleter<wp_cursor_shape_manager_v1>
    : WaylandDestroyFunction<wp_cursor_shape_manager_v1_destroy> {};
template <>
struct WaylandDeleter<wp_cursor_shape_device_v1>
    : WaylandDestroyFunction<wp_cursor_shape_device_v1_destroy> {};
template <>
struct WaylandDeleter<zwp_pointer_gestures_v1> {
  void operator()(zwp_pointer_gestures_v1* gestures) const {
    if (zwp_pointer_gestures_v1_get_version(gestures) >=
        ZWP_POINTER_GESTURES_V1_RELEASE_SINCE_VERSION) {
      zwp_pointer_gestures_v1_release(gestures);
    } else {
      zwp_pointer_gestures_v1_destroy(gestures);
    }
  }
};
template <>
struct WaylandDeleter<zwp_pointer_gesture_pinch_v1>
    : WaylandDestroyFunction<zwp_pointer_gesture_pinch_v1_destroy> {};
template <>
struct WaylandDeleter<zwp_pointer_gesture_hold_v1>
    : WaylandDestroyFunction<zwp_pointer_gesture_hold_v1_destroy> {};
template <>
struct WaylandDeleter<zwp_text_input_manager_v3>
    : WaylandDestroyFunction<zwp_text_input_manager_v3_destroy> {};
template <>
struct WaylandDeleter<zwp_text_input_v3>
    : WaylandDestroyFunction<zwp_text_input_v3_destroy> {};

// An owned Wayland object, destroyed when this goes out of scope.
//
// Objects must be destroyed before the wl_display they were created from, and
// child objects (e.g. an xdg_toplevel) before their parent (e.g. the
// xdg_surface). Class members are destroyed in reverse order, so parents must
// be declared first.
//
// Proxy wrappers share the type of the object they wrap, but must be
// destroyed with wl_proxy_wrapper_destroy, so can't be held in this.
template <typename T>
using WaylandObject = std::unique_ptr<T, WaylandDeleter<T>>;

// Owning handles for the Wayland objects the embedder uses.
using WlDisplay = WaylandObject<wl_display>;
using WlEventQueue = WaylandObject<wl_event_queue>;
using WlRegistry = WaylandObject<wl_registry>;
using WlCompositor = WaylandObject<wl_compositor>;
using WlSubcompositor = WaylandObject<wl_subcompositor>;
using WlShm = WaylandObject<wl_shm>;
using WlShmPool = WaylandObject<wl_shm_pool>;
using WlBuffer = WaylandObject<wl_buffer>;
using WlRegion = WaylandObject<wl_region>;
using WlOutput = WaylandObject<wl_output>;
using WlSeat = WaylandObject<wl_seat>;
using WlPointer = WaylandObject<wl_pointer>;
using WlKeyboard = WaylandObject<wl_keyboard>;
using WlTouch = WaylandObject<wl_touch>;
using WlDataDeviceManager = WaylandObject<wl_data_device_manager>;
using WlDataDevice = WaylandObject<wl_data_device>;
using WlDataSource = WaylandObject<wl_data_source>;
using WlSurface = WaylandObject<wl_surface>;
using WlSubsurface = WaylandObject<wl_subsurface>;
using XdgWmBase = WaylandObject<xdg_wm_base>;
using XdgPositioner = WaylandObject<xdg_positioner>;
using XdgSurface = WaylandObject<xdg_surface>;
using XdgToplevel = WaylandObject<xdg_toplevel>;
using XdgPopup = WaylandObject<xdg_popup>;
using XdgWmDialogV1 = WaylandObject<xdg_wm_dialog_v1>;
using XdgDialogV1 = WaylandObject<xdg_dialog_v1>;
using XdgActivationV1 = WaylandObject<xdg_activation_v1>;
using XdgActivationTokenV1 = WaylandObject<xdg_activation_token_v1>;
using XdgSystemBellV1 = WaylandObject<xdg_system_bell_v1>;
using ZxdgDecorationManagerV1 = WaylandObject<zxdg_decoration_manager_v1>;
using ZxdgToplevelDecorationV1 = WaylandObject<zxdg_toplevel_decoration_v1>;
using ZxdgOutputManagerV1 = WaylandObject<zxdg_output_manager_v1>;
using ZxdgOutputV1 = WaylandObject<zxdg_output_v1>;
using ZwpLinuxDmabufV1 = WaylandObject<zwp_linux_dmabuf_v1>;
using ZwpLinuxDmabufFeedbackV1 = WaylandObject<zwp_linux_dmabuf_feedback_v1>;
using ZwpLinuxBufferParamsV1 = WaylandObject<zwp_linux_buffer_params_v1>;
using WpLinuxDrmSyncobjManagerV1 =
    WaylandObject<wp_linux_drm_syncobj_manager_v1>;
using WpLinuxDrmSyncobjSurfaceV1 =
    WaylandObject<wp_linux_drm_syncobj_surface_v1>;
using WpLinuxDrmSyncobjTimelineV1 =
    WaylandObject<wp_linux_drm_syncobj_timeline_v1>;
using WpViewporter = WaylandObject<wp_viewporter>;
using WpViewport = WaylandObject<wp_viewport>;
using WpFractionalScaleManagerV1 =
    WaylandObject<wp_fractional_scale_manager_v1>;
using WpFractionalScaleV1 = WaylandObject<wp_fractional_scale_v1>;
using WpPresentation = WaylandObject<wp_presentation>;
using WpAlphaModifierV1 = WaylandObject<wp_alpha_modifier_v1>;
using WpAlphaModifierSurfaceV1 = WaylandObject<wp_alpha_modifier_surface_v1>;
using WpFifoManagerV1 = WaylandObject<wp_fifo_manager_v1>;
using WpFifoV1 = WaylandObject<wp_fifo_v1>;
using WpCursorShapeManagerV1 = WaylandObject<wp_cursor_shape_manager_v1>;
using WpCursorShapeDeviceV1 = WaylandObject<wp_cursor_shape_device_v1>;
using ZwpPointerGesturesV1 = WaylandObject<zwp_pointer_gestures_v1>;
using ZwpPointerGesturePinchV1 = WaylandObject<zwp_pointer_gesture_pinch_v1>;
using ZwpPointerGestureHoldV1 = WaylandObject<zwp_pointer_gesture_hold_v1>;
using ZwpTextInputManagerV3 = WaylandObject<zwp_text_input_manager_v3>;
using ZwpTextInputV3 = WaylandObject<zwp_text_input_v3>;

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_WAYLAND_WAYLAND_OBJECT_H_
