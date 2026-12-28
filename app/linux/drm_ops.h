// okarina-linux's DRM device: the card opened, its connectors and CRTCs
// listed for kms::choose, and kms::Ops over libdrm. Built
// only for the device (the host tests drive kms.cpp over a fake).
#ifndef APP_LINUX_DRM_OPS_H
#define APP_LINUX_DRM_OPS_H

#include <stddef.h>

#include "kms.h"

namespace kms {

struct Device;

// Open the DRM card and its KMS resources. On failure return null and fill err.
Device* device_open(const char* path, char* err, size_t err_size);
void device_close(Device* d);

const Connector* connectors(const Device* d, int* n);
const uint32_t* crtcs(const Device* d, int* n);
Ops ops(Device* d);

// A buffer the CPU draws into and a panel scans out (message.h): a dumb buffer of w x h at 32 bits
// a pixel, XRGB8888, its framebuffer and its mapping (`docs/reference/drm dumb buffers (excerpts)
// - kernel.org.txt`: CREATE_DUMB, then ADDFB, then MAP_DUMB). `px` holds pitch / 4 pixels a row.
struct Dumb {
  uint32_t handle = 0, fb = 0, pitch = 0;
  uint64_t size = 0;
  uint32_t* px = nullptr;
};
// Makes it: false with `err` naming the step that failed (nothing is left made).
bool dumb_create(Device* d, uint32_t w, uint32_t h, Dumb* b, char* err, size_t err_size);
// Scans it out on the panel by a mode set: 0 or a negative errno.
int dumb_show(Device* d, const Panel& p, const Dumb& b);
// Unmaps it, removes its framebuffer (a panel showing it goes off) and frees it.
void dumb_destroy(Device* d, Dumb* b);

}  // namespace kms

#endif  // APP_LINUX_DRM_OPS_H
