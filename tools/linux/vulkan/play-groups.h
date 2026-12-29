// Group consecutive draws only inside one pass. Each instance reads its
// own vertex constants and the fragment stage reads the first record.
#pragma once
#include "native.h"

// The long runs in the Plus lightning traces used triangles with the RGB
// factors SRC_ALPHA and ONE (12-vulkan.md). Other materials keep the
// single-draw vertex shader, even on a driver with a large uniform range.
static inline int instance_material(State state) {
  return state.mode == 4 && state.blend && state.sr == 770 && state.dr == 1;
}

static inline int instance_count(const ReplayBuffers *out, int first, int end) {
  const Scene *s = out->frame;
  const Draw *a = &s->d[first];
  // A group either repeats one mesh or traverses consecutive triangle lists.
  // Never switch between the two layouts inside one Vulkan draw.
  uint32_t step = 0;
  if (a->count == PlayGroupVertices && !a->index && first + 1 < end &&
      out->offsets[first] != out->offsets[first + 1])
    step = PlayGroupVertices * (out->packed[first] ? out->packed_stride : (uint32_t)Stride);
  int n = 1;
  for (; n < PlayInstances && first + n < end; ++n) {
    int j = first + n;
    const Draw *b = &s->d[j];
    if (!s->same_fragment[j] || out->slots[first] != out->slots[j] ||
        out->offsets[first] + n * step != out->offsets[j] ||
        out->packed[first] != out->packed[j] ||
        a->count != b->count || a->index != b->index || a->uniform + n * Block != b->uniform ||
        memcmp(s->blend[first], s->blend[j], sizeof s->blend[j]) ||
        memcmp(&s->viewport[first], &s->viewport[j], sizeof s->viewport[j]))
      break;
  }
  return n;
}
