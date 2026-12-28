// Direct Vulkan scan-out on Linux. Call on the render thread under the present lock.
#ifndef APP_LINUX_VULKAN_KMS_H
#define APP_LINUX_VULKAN_KMS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Panel 0 is the upper screen. Clock identities are opaque and valid while attached.
bool vulkan_kms_size(int panel, uint32_t* w, uint32_t* h);
void* vulkan_kms_clock(int panel);
bool vulkan_kms_threaded(void);
// One distinct linear DMA-BUF per slot, at panel size. The caller retains fd.
// BGRA bytes map to XRGB8888, RGBA to XBGR8888. Pitch and offset are bytes.
bool vulkan_kms_register(int panel, int slot, int fd, uint32_t pitch, uint32_t offset, bool bgra);
// Register four slots (0..3) before acquiring. One acquisition at a time per panel.
// Returns -1 on failure. Reacquisition follows the replacing page flip's event.
int vulkan_kms_acquire(int panel);
// Takes ownership of the Vulkan release SYNC_FD even on failure. Pass -1 only
// when the producer has already waited for completion.
bool vulkan_kms_present(int panel, int slot, int sync_fd);
// Also valid for partial setup and abandoned acquisitions. The caller retires
// its own GPU work before freeing images.
void vulkan_kms_release(int panel);

#ifdef __cplusplus
}
#endif
#endif
