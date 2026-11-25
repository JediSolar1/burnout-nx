#pragma once
#include <cstdint>
namespace renut::gpu {
// Base render-target classification reference. No camera/viewport hooks or
// widened guest allocations are qualified for Burnout.
uint32_t GuestScreenWidth();
}
