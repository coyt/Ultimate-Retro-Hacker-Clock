#pragma once
#include <pde_vm.h>

namespace sketch_gallery {
// The copying collector divides the arena into two equal halves. Some of the
// artist's pattern helpers allocate a 123 KB pixels[] array plus temporaries.
constexpr size_t arenaBytes = 512 * 1024;

inline void applyLimits(pde::Vm& vm) {
    vm.limits.stack_slots = 2048;
    vm.limits.steps = 4000000;
    vm.limits.ms = 1500;
}
}
