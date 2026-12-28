// Mesh reuse in the Vulkan player: page invalidation, new stores and eviction.
#include "kept.h"
#include "pica_test.h"
#include <string.h>
#include <initializer_list>

namespace {
int fail_zeroed;
void* partial;
}  // namespace

extern "C" void* __real_calloc(size_t, size_t);
extern "C" void* __wrap_calloc(size_t n, size_t size) {
  if (!fail_zeroed) return __real_calloc(n, size);
  if (!--fail_zeroed) return nullptr;
  return partial = __real_calloc(n, size);
}
extern "C" void __real_free(void*);
extern "C" void __wrap_free(void* p) {
  if (p == partial) partial = nullptr;
  __real_free(p);
}

namespace {

void arrays() {
  kept::Cache cache;
  pica::Draw d = {};
  d.count = 3;
  const uint32_t offsets[12] = {};
  for (int fail : {1, 2, 2}) {
    fail_zeroed = fail;
    cache.put(d, 0, 2, 0, offsets);
    CHECK(!fail_zeroed && !partial && !cache.find(d));
    cache.written(0, 1);
  }
  cache.put(d, 0, 2, 0, offsets);
  CHECK(cache.find(d) && cache.good(*cache.find(d)));
  cache.written(0, 1);
  CHECK(!cache.good(*cache.find(d)));
}

// A draw of `count` indices at `index`, array 0 at `a` with stride 16 and array 2 at `b` with 8.
pica::Draw mesh(uint32_t index, uint32_t count, uint32_t a, uint32_t b) {
  pica::Draw d;
  memset(&d, 0, sizeof d);
  d.index_addr = index, d.count = count;
  d.buffer[0] = {true, a, 16};
  d.buffer[2] = {true, b, 8};
  return d;
}

void table() {
  // Vertices 512 to 515: array 0's lie on its third page, array 2's on its second.
  const uint32_t index = 0x20010800, a = 0x20020000, b = 0x20030000, lo = 512, hi = 515;
  const pica::Draw d = mesh(index, 6, a, b);
  const uint32_t at[12] = {100, 0, 200};
  kept::Cache k;
  CHECK(k.find(d) == nullptr);
  k.written(index, 12);  // before any entry
  k.put(d, lo, hi, 40, at);
  const kept::Arrays* e = k.find(d);
  CHECK(e != nullptr && k.good(*e) && e->lo == lo && e->hi == hi && e->index_at == 40);
  CHECK(e->vertex_at[0] == 100 && e->vertex_at[2] == 200 && e->used == 5);
  CHECK(e->first(0) == a + 8192 && e->bytes(0) == 64 && e->first(2) == b + 4096 && e->bytes(2) == 32);
  // Anything that names other bytes is another entry.
  pica::Draw o = d;
  o.count = 3;
  CHECK(k.find(o) == nullptr);
  o = d, o.index_addr += 2;
  CHECK(k.find(o) == nullptr);
  o = d, o.buffer[0].addr += 16;
  CHECK(k.find(o) == nullptr);
  o = d, o.buffer[2].stride = 12;
  CHECK(k.find(o) == nullptr);
  o = d, o.buffer[2].used = false;
  CHECK(k.find(o) == nullptr);
  o = d, o.buffer[1] = {true, b, 8};
  CHECK(k.find(o) == nullptr);
  // Nor is one taken for another that falls into its set (one in kSets does).
  uint32_t taken = 0;
  for (uint32_t i = 1; i < 16 * kept::Cache::kSets; ++i) {
    o = d, o.count += i;
    taken += k.find(o) != nullptr;
    o = d, o.index_addr += 2 * i;
    taken += k.find(o) != nullptr;
    o = d, o.buffer[0].addr += 16 * i;
    taken += k.find(o) != nullptr;
    o = d, o.buffer[2].addr += 8 * i;
    taken += k.find(o) != nullptr;
    o = d, o.buffer[1] = {true, b + 8 * i, 8};
    taken += k.find(o) != nullptr;
  }
  CHECK(taken == 0);
  // An array the draw does not use has no say.
  o = d, o.buffer[1] = {false, 0x1234, 77};
  CHECK(k.find(o) == k.find(d));
  // The writes.
  const struct {
    const char* what;
    uint32_t addr, size;
    bool good;
  } writes[] = {
      {"the indices", index, 12, false},
      {"the first byte of the indices' page", 0x20010000, 1, false},
      {"the last byte before that page", 0x2000FFFF, 1, true},
      {"the page before it, whole", 0x2000F000, 4096, true},
      {"into that page by one byte", 0x2000F000, 4097, false},
      {"the first byte after it", 0x20011000, 1, true},
      {"array 0's first page: no vertex fetched lies there", a, 4096, true},
      {"its second", a + 4096, 4096, true},
      {"its third, the vertices'", a + 8192, 16, false},
      {"past the last vertex, on that page", a + 8192 + 64, 4, false},
      {"its fourth", a + 12288, 4, true},
      {"array 2's first page", b, 4096, true},
      {"its second, the vertices'", b + 4096, 4, false},
      {"nothing, inside the indices", index, 0, true},
      {"all of it", 0x20000000, 0x100000, false},
      {"VRAM at the same offset", 0x18010800, 12, true},
  };
  for (const auto& w : writes) {
    k.put(d, lo, hi, 40, at);
    k.written(w.addr, w.size);
    e = k.find(d);
    const bool ok = e != nullptr && k.good(*e) == w.good;
    if (!ok) printf("table: %s\n", w.what);
    CHECK(ok);
  }
  // An index list and an array over three pages each: a write to any of them spoils the entry.
  const uint32_t long_index = 0x20040000, long_a = 0x20050000;
  const pica::Draw l = mesh(long_index, 4500, long_a, b);
  for (uint32_t i = 0; i < 8; ++i) {
    k.put(l, 0, 700, 40, at);
    e = k.find(l);
    CHECK(e != nullptr && k.good(*e) && e->bytes(0) == 11216);
    k.written((i < 4 ? long_index : long_a) + 4096 * (i % 4), 1);
    if (k.good(*e) != (i % 4 == 3)) printf("table: page %u of the %s\n", i % 4, i < 4 ? "indices" : "array");
    CHECK(k.good(*e) == (i % 4 == 3));  // the fourth page is not theirs
  }
  // Written, then copied: good, also when nothing was copied in between.
  k.written(index, 12);
  k.put(d, lo, hi, 60, at);
  e = k.find(d);
  CHECK(e != nullptr && k.good(*e) && e->index_at == 60);
  // Another mesh copied later does not hide a write that came before it.
  k.written(index, 12);
  k.put(mesh(0x20110000, 6, 0x20120000, 0x20130000), 0, 3, 80, at);
  CHECK(!k.good(*k.find(d)));
  // A store given up.
  k.put(d, lo, hi, 60, at);
  k.new_store();
  CHECK(!k.good(*k.find(d)));
  k.put(d, lo, hi, 0, at);
  CHECK(k.good(*k.find(d)));
  // Room: `d`, copied first and asked for all the time, outlives four times the table's meshes;
  // and the table still takes new ones.
  const uint32_t n = 4 * kept::Cache::kSets * kept::Cache::kWays;
  for (uint32_t i = 0; i < n; ++i) {
    const pica::Draw m = mesh(0x21000000 + 16 * i, 6, 0x22000000 + 64 * i, 0x23000000 + 32 * i);
    k.put(m, 0, 3, 4 * i, at);
    e = k.find(m);
    if (e == nullptr || !k.good(*e) || e->index_at != 4 * i) printf("table: mesh %u\n", i);
    CHECK(e != nullptr && k.good(*e) && e->index_at == 4 * i);
    e = k.find(d);
    if (e == nullptr) printf("table: lost after mesh %u\n", i);
    CHECK(e != nullptr && k.good(*e));
  }
}

}  // namespace

int main() {
  arrays();
  table();
  return pass("kept");
}
