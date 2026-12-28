#pragma once
#include <stdint.h>

namespace targets {
// Linear heap in the replay's physical address space.
constexpr uint32_t kFcramPhysical = 0x20000000, kFcramBytes = 0x08000000;
}  // namespace targets
