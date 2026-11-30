# wayland_protocols

Wayland client protocol bindings used by the Linux Next embedder
(`//flutter/shell/platform/linux_next`).

The bindings are generated with `wayland-scanner` 1.18.0, the version of
libwayland in the build sysroot. Newer versions of `wayland-scanner` generate
code that requires libwayland 1.20 or later.

The core protocol is generated too, so core interfaces can be used at newer
versions than the libwayland in the sysroot. The generated interfaces have
hidden visibility so they don't clash with those exported by libwayland.

| Files | Source |
| --- | --- |
| `wayland-*` | [`protocol/wayland.xml`](https://gitlab.freedesktop.org/wayland/wayland/-/blob/1.24.0/protocol/wayland.xml) from wayland 1.24.0 |
| `alpha-modifier-v1-*` | [`staging/alpha-modifier/alpha-modifier-v1.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/staging/alpha-modifier/alpha-modifier-v1.xml) from wayland-protocols 1.47 |
| `cursor-shape-v1-*` | [`staging/cursor-shape/cursor-shape-v1.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/staging/cursor-shape/cursor-shape-v1.xml) from wayland-protocols 1.47 |
| `fifo-v1-*` | [`staging/fifo/fifo-v1.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/staging/fifo/fifo-v1.xml) from wayland-protocols 1.47 |
| `fractional-scale-v1-*` | [`staging/fractional-scale/fractional-scale-v1.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/staging/fractional-scale/fractional-scale-v1.xml) from wayland-protocols 1.47 |
| `linux-dmabuf-v1-*` | [`stable/linux-dmabuf/linux-dmabuf-v1.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/stable/linux-dmabuf/linux-dmabuf-v1.xml) from wayland-protocols 1.47 |
| `linux-drm-syncobj-v1-*` | [`staging/linux-drm-syncobj/linux-drm-syncobj-v1.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/staging/linux-drm-syncobj/linux-drm-syncobj-v1.xml) from wayland-protocols 1.47 |
| `pointer-gestures-unstable-v1-*` | [`unstable/pointer-gestures/pointer-gestures-unstable-v1.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/unstable/pointer-gestures/pointer-gestures-unstable-v1.xml) from wayland-protocols 1.47 |
| `presentation-time-*` | [`stable/presentation-time/presentation-time.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/stable/presentation-time/presentation-time.xml) from wayland-protocols 1.47 |
| `tablet-v2-*` | [`stable/tablet/tablet-v2.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/stable/tablet/tablet-v2.xml) from wayland-protocols 1.47 |
| `text-input-unstable-v3-*` | [`unstable/text-input/text-input-unstable-v3.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/unstable/text-input/text-input-unstable-v3.xml) from wayland-protocols 1.47 |
| `viewporter-*` | [`stable/viewporter/viewporter.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/stable/viewporter/viewporter.xml) from wayland-protocols 1.47 |
| `xdg-activation-v1-*` | [`staging/xdg-activation/xdg-activation-v1.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/staging/xdg-activation/xdg-activation-v1.xml) from wayland-protocols 1.47 |
| `xdg-decoration-unstable-v1-*` | [`unstable/xdg-decoration/xdg-decoration-unstable-v1.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml) from wayland-protocols 1.47 |
| `xdg-dialog-v1-*` | [`staging/xdg-dialog/xdg-dialog-v1.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/staging/xdg-dialog/xdg-dialog-v1.xml) from wayland-protocols 1.47 |
| `xdg-output-unstable-v1-*` | [`unstable/xdg-output/xdg-output-unstable-v1.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/unstable/xdg-output/xdg-output-unstable-v1.xml) from wayland-protocols 1.47 |
| `xdg-shell-*` | [`stable/xdg-shell/xdg-shell.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/stable/xdg-shell/xdg-shell.xml) from wayland-protocols 1.47 |
| `xdg-system-bell-v1-*` | [`staging/xdg-system-bell/xdg-system-bell-v1.xml`](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.47/staging/xdg-system-bell/xdg-system-bell-v1.xml) from wayland-protocols 1.47 |

The protocols are under the MIT license in `LICENSE`, except for
`text-input-unstable-v3`, which has its own license in its files.

To add or update a protocol, build `wayland-scanner` from the
[1.18.0 release](https://gitlab.freedesktop.org/wayland/wayland/-/tree/1.18.0)
and run:

```sh
wayland-scanner -c client-header <name>.xml <name>-client-protocol.h
wayland-scanner private-code <name>.xml <name>-protocol.c
```

Then add the protocol to `BUILD.gn`.
