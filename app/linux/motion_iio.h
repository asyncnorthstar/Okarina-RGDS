#pragma once

namespace motion_iio {
// The RG DS hinge-up check (2026-12-28) confirmed that (-X,Y,-Z) needs
// another half turn about Z. Apply the same proper rotation to both sensors
// so gravity follows the integrated pitch and roll.
inline void to_screen(float v[3]) {
  v[1] = -v[1];
  v[2] = -v[2];
}
}  // namespace motion_iio
