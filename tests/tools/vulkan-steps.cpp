#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include "boundary.h"
#include "game-steps.h"

uint32_t boss_unread() { return 15; }
void boss_span_step() {}

int main() {
  using namespace boss_steps;
  using boundary::InterpAudio;
  // Exercise the player's sliding history with fixed timestamps.
  playing = ready_only = true;
  count = 3;
  samples[1].ready = true;
  samples[1].wall = 34000000;
  begin(10, 2, 69, InterpAudio::kLow);
  assert(count == 3 && samples[0].ready);
  Sample &s = samples[2], &last = samples[1];
  last.ready = true;
  last.wall = 67000000;
  s.wall = 101000000;
  s.cpu = 17000000;
  auto allow = [] { return eligible(false, false, InterpAudio::kLow); };
  assert(allow() && !busy_limit(false) && !skip(false));
  assert(!eligible(false, false, InterpAudio::kInactive));
  auto reject = [&](auto &field, auto value) {
    auto keep = field;
    field = value;
    assert(!allow());
    field = keep;
  };
  count = 2;
  assert(!isolated_dip(s));
  count = 3;
  reject(playing, false);
  reject(ready_only, false);
  reject(last.ready, false);
  reject(samples[0].ready, false);
  reject(s.unread, 14u);
  reject(s.busy, -1);
  reject(s.busy, 70);
  reject(s.backlog, 1u);
  reject(s.backlog, 3u);
  reject(s.cpu, 18000000ull);
  reject(s.wall, 105000000ull);
  reject(samples[0].wall, 29000000ull);
  assert(allow());
  draw();
  begin(12, 2, 50, InterpAudio::kLow);
  s.wall = 134000000;
  s.cpu = 34000000;
  assert(samples[1].extra && !samples[1].ready && !allow());
  // One ready step between two dips is still pressure on the mixer.
  begin(14, 2, 50, InterpAudio::kReady);
  s.wall = 167000000;
  s.cpu = 51000000;
  begin(16, 2, 50, InterpAudio::kLow);
  s.wall = 200000000;
  s.cpu = 68000000;
  assert(!samples[0].ready && samples[1].ready && !allow());
  samples[0].ready = true;
  assert(allow());
  report();
}
