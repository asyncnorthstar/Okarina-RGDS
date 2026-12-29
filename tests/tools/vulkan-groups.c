// Adjacent draws share one call only while every live binding agrees.
#include "play-groups.h"
#include <assert.h>

static void materials(void) {
  const State additive = {.mode = 4, .blend = 1, .sr = 770, .dr = 1};
  assert(instance_material(additive));
  State other = additive;
  other.mode = 5;
  assert(!instance_material(other));
  other = additive;
  other.blend = 0;
  assert(!instance_material(other));
  other = additive;
  other.sr = 1;
  assert(!instance_material(other));
  other = additive;
  other.dr = 771;
  assert(!instance_material(other));
}

int main(void) {
  materials();
  enum { first = 3, cut = first + 2, next = first + PlayInstances, end = next + 3 };
  static Scene scene;
  int slots[end];
  uint64_t offsets[end];
  ReplayBuffers out = {.frame = &scene, .slots = slots, .offsets = offsets};
  for (int i = first; i < end; ++i) {
    slots[i] = 7;
    offsets[i] = 1024;
    scene.d[i] = (Draw){.count = 6, .index = 32, .uniform = i * Block};
    scene.same_fragment[i] = i != first;
  }
  // Pass ends are exclusive, even with compatible draws immediately after.
  assert(instance_count(&out, first, first + 1) == 1);
  assert(instance_count(&out, first, cut) == cut - first);
  assert(instance_count(&out, first, next) == PlayInstances);
  assert(instance_count(&out, first, end) == PlayInstances);
  assert(instance_count(&out, next, end) == end - next);

  scene.same_fragment[cut] = 0;
  assert(instance_count(&out, first, end) == cut - first);
  assert(instance_count(&out, cut - 1, end) == 1);
  assert(instance_count(&out, cut, next) == next - cut);
  scene.same_fragment[cut] = 1;

  // Change exactly one field, with matching draws on both sides.
#define SPLIT(field) do { \
    ++(field); \
    assert(instance_count(&out, first, end) == cut - first); \
    --(field); \
  } while (0)
  SPLIT(slots[cut]);
  SPLIT(offsets[cut]);
  SPLIT(out.packed[cut]);
  SPLIT(scene.d[cut].count);
  SPLIT(scene.d[cut].index);
  SPLIT(scene.d[cut].uniform);
  SPLIT(scene.blend[cut][3]);
  SPLIT(scene.viewport[cut].rect[3]);
  SPLIT(scene.viewport[cut].min_depth);
  SPLIT(scene.viewport[cut].max_depth);
  // Consecutive triangle lists address one record per sublist. A hole,
  // an index list or a switch to identical offsets ends the group.
  _Static_assert(PlayGroupVertices % 3 == 0, "whole triangles");
  for (int packed = 0; packed <= 1; ++packed) {
    out.packed_stride = PackedStride;
    const int step = PlayGroupVertices * (packed ? PackedStride : Stride);
    for (int i = first; i < end; ++i) {
      out.packed[i] = packed;
      offsets[i] = 1024 + i * step;
      scene.d[i].count = PlayGroupVertices;
      scene.d[i].index = 0;
    }
    assert(instance_count(&out, first, cut) == cut - first);
    assert(instance_count(&out, first, end) == PlayInstances);
    SPLIT(offsets[cut]);
    SPLIT(scene.d[cut].count);
    SPLIT(scene.d[cut].index);
    SPLIT(scene.d[cut].uniform);
    offsets[cut] = offsets[cut - 1];
    assert(instance_count(&out, first, end) == cut - first);
    assert(instance_count(&out, cut - 1, end) == 2);
    offsets[cut] += step;
    for (int i = first; i < end; ++i) scene.d[i].index = 32;
    assert(instance_count(&out, first, end) == 1);
    for (int i = first; i < end; ++i) offsets[i] = 1024;
    assert(instance_count(&out, first, end) == PlayInstances);
  }
#undef SPLIT
  assert(instance_count(&out, first, end) == PlayInstances);
}
