// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/linux_next/wayland/dmabuf_buffer.h"

#include <drm_fourcc.h>

#include <algorithm>

#include "flutter/fml/logging.h"

namespace flutter {

namespace {

struct CreateResult {
  bool done = false;
  wl_buffer* buffer = nullptr;
};

void ParamsCreated(void* data,
                   zwp_linux_buffer_params_v1* params,
                   wl_buffer* buffer) {
  auto* result = static_cast<CreateResult*>(data);
  result->done = true;
  result->buffer = buffer;
}

void ParamsFailed(void* data, zwp_linux_buffer_params_v1* params) {
  static_cast<CreateResult*>(data)->done = true;
}

const zwp_linux_buffer_params_v1_listener kParamsListener = {
    .created = ParamsCreated,
    .failed = ParamsFailed,
};

}  // namespace

const uint32_t DmabufBuffer::kFormat = DRM_FORMAT_ARGB8888;

std::unique_ptr<DmabufBuffer> DmabufBuffer::Create(
    GpuDevice* gpu,
    EGLManager* egl,
    VulkanDevice* vulkan,
    wl_display* display,
    wl_event_queue* queue,
    zwp_linux_dmabuf_v1* dmabuf,
    const std::vector<uint64_t>& modifiers,
    int width,
    int height,
    bool depth_stencil) {
  std::unique_ptr<DmabufBuffer> buffer(
      new DmabufBuffer(gpu, egl, width, height));
  if (!buffer->Initialize(vulkan, display, queue, dmabuf, modifiers,
                          depth_stencil)) {
    return nullptr;
  }
  return buffer;
}

DmabufBuffer::DmabufBuffer(GpuDevice* gpu,
                           EGLManager* egl,
                           int width,
                           int height)
    : RenderBuffer(egl, width, height), gpu_(gpu) {}

DmabufBuffer::~DmabufBuffer() = default;

bool DmabufBuffer::Initialize(VulkanDevice* vulkan,
                              wl_display* display,
                              wl_event_queue* queue,
                              zwp_linux_dmabuf_v1* dmabuf,
                              const std::vector<uint64_t>& modifiers,
                              bool depth_stencil) {
  // Use explicit modifiers if both the compositor and EGL support them, as
  // this allows the driver to pick an optimal (e.g. compressed or tiled)
  // layout that the compositor can still read. Otherwise the driver chooses
  // the layout implicitly, which is only done if the compositor accepts
  // DRM_FORMAT_MOD_INVALID, as using an unsupported modifier is a protocol
  // error.
  std::vector<uint64_t> usable_modifiers;
  if (gpu_->supports_dmabuf_modifiers()) {
    usable_modifiers = modifiers;
  } else if (std::find(modifiers.begin(), modifiers.end(),
                       DRM_FORMAT_MOD_INVALID) != modifiers.end()) {
    usable_modifiers = {DRM_FORMAT_MOD_INVALID};
  }
  image_ = DmabufImage::Create(gpu_, egl(), vulkan, usable_modifiers, width(),
                               height());
  if (!image_) {
    return false;
  }

  if (!CreateFramebuffer(GL_TEXTURE_2D, image_->texture(), depth_stencil)) {
    return false;
  }

  // The import is waited for on a private queue, so other events aren't
  // dispatched while waiting.
  WlEventQueue create_queue(wl_display_create_queue(display));
  auto* dmabuf_wrapper = static_cast<zwp_linux_dmabuf_v1*>(
      wl_proxy_create_wrapper(reinterpret_cast<wl_proxy*>(dmabuf)));
  wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(dmabuf_wrapper),
                     create_queue.get());
  ZwpLinuxBufferParamsV1 params(
      zwp_linux_dmabuf_v1_create_params(dmabuf_wrapper));
  wl_proxy_wrapper_destroy(dmabuf_wrapper);

  uint64_t modifier = image_->modifier();
  for (size_t i = 0; i < image_->n_planes(); i++) {
    const GpuDevice::DmabufPlane& plane = image_->planes()[i];
    zwp_linux_buffer_params_v1_add(params.get(), plane.fd, i, plane.offset,
                                   plane.stride, modifier >> 32,
                                   modifier & 0xffffffff);
  }
  CreateResult result;
  zwp_linux_buffer_params_v1_add_listener(params.get(), &kParamsListener,
                                          &result);
  zwp_linux_buffer_params_v1_create(params.get(), width(), height(), kFormat,
                                    0);
  while (!result.done) {
    if (wl_display_roundtrip_queue(display, create_queue.get()) < 0) {
      FML_LOG(ERROR) << "Failed to share buffer with the compositor";
      return false;
    }
  }
  if (result.buffer == nullptr) {
    FML_LOG(ERROR) << "Wayland compositor could not import buffer";
    return false;
  }
  wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(result.buffer), queue);
  SetBuffer(WlBuffer(result.buffer));

  return true;
}

}  // namespace flutter
