// Android WSI. The app owns the windows under its present lock. The render
// thread presents. The UI thread retires the swapchains on pause.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
struct ANativeWindow *android_window(int panel);
void *android_clock(int panel);
// 1 acquired, 0 temporarily unavailable, -1 fatal error.
int android_begin(int panel, int *width, int *height, bool *changed);
bool android_stale(int panel);
bool android_timing(void);
bool android_period(void *clock, int64_t times[3]);
bool android_present_at(void *clock, int64_t time);
bool android_next_frame(void *clock, uint64_t *id);
bool android_frame_time(void *clock, uint64_t id, int64_t *time);
#ifdef __cplusplus
}
#endif
