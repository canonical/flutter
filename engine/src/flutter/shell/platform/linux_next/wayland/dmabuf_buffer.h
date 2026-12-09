// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_LINUX_NEXT_WAYLAND_DMABUF_BUFFER_H_
#define FLUTTER_SHELL_PLATFORM_LINUX_NEXT_WAYLAND_DMABUF_BUFFER_H_

#include <cstdint>
#include <memory>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/linux_next/dmabuf_image.h"
#include "flutter/shell/platform/linux_next/render_buffer.h"
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/wayland-client-protocol.h"

// Uses the core protocol, so is included after it.
#include "flutter/shell/platform/linux_next/third_party/wayland_protocols/linux-dmabuf-v1-client-protocol.h"

namespace flutter {

// A GPU buffer that Flutter renders into and the compositor displays
// directly, without any copies.
//
// The buffer is allocated with GBM, imported into GL as a framebuffer and
// shared with the compositor as a dmabuf.
class DmabufBuffer : public RenderBuffer {
 public:
  // Allocates a buffer of the given size in pixels.
  //
  // |modifiers| are the layouts the compositor supports for the buffer
  // format. The driver only chooses the layout implicitly if they include
  // DRM_FORMAT_MOD_INVALID.
  //
  // The wl_buffer is created using |dmabuf| on |display|, and its events are
  // dispatched on |queue|, or the default queue if it is nullptr. Blocks
  // until the compositor has imported the buffer, returning nullptr if it
  // can't.
  //
  // If |depth_stencil| is true a depth/stencil attachment is added to the
  // framebuffer.
  //
  // If |vulkan| is set, the buffer is also imported into Vulkan.
  //
  // |gpu| must be the device |egl| renders on, and outlive the buffer.
  //
  // Must be called with the render context current.
  static std::unique_ptr<DmabufBuffer> Create(
      GpuDevice* gpu,
      EGLManager* egl,
      VulkanDevice* vulkan,
      wl_display* display,
      wl_event_queue* queue,
      zwp_linux_dmabuf_v1* dmabuf,
      const std::vector<uint64_t>& modifiers,
      int width,
      int height,
      bool depth_stencil);

  ~DmabufBuffer() override;

  // |RenderBuffer|
  // DRM_FORMAT_MOD_INVALID if the driver chose the layout implicitly.
  uint64_t modifier() const override { return image_->modifier(); }

  // |RenderBuffer|
  VkImage vulkan_image() const override { return image_->vulkan_image(); }

  // |RenderBuffer|
  int dmabuf_fd() const override { return image_->fd(); }

  // |RenderBuffer|
  bool PrepareToPresent() override { return true; }

  // The DRM format all buffers use.
  static const uint32_t kFormat;

 private:
  DmabufBuffer(GpuDevice* gpu, EGLManager* egl, int width, int height);

  bool Initialize(VulkanDevice* vulkan,
                  wl_display* display,
                  wl_event_queue* queue,
                  zwp_linux_dmabuf_v1* dmabuf,
                  const std::vector<uint64_t>& modifiers,
                  bool depth_stencil);

  GpuDevice* gpu_;
  std::unique_ptr<DmabufImage> image_;

  FML_DISALLOW_COPY_AND_ASSIGN(DmabufBuffer);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_LINUX_NEXT_WAYLAND_DMABUF_BUFFER_H_
