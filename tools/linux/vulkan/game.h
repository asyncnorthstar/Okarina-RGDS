#pragma once
#include "composition.h"
#include "replay.h"

#include "fight.h"
#include "panel-size.h"

namespace boss {
#ifdef __ANDROID__
void android_ready();
void android_game(const char *files, const char *libs, const char *elf,
                  const char *romfs, bool warm);
#endif
bool live_lists();
void reset_game();
#ifndef __ANDROID__
void compare_lower(bool enable);
uint64_t lower_content();
#endif
void with_game(void (*play)(void *), void *arg);
int game_frame(Session *session, const uint8_t *record, uint32_t size,
               uint32_t k);
uint32_t game_texture(int screen, uint32_t *rows, uint32_t *width,
                      uint32_t *height);
} // namespace boss
