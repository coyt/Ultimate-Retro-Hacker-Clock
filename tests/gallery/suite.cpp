// Run the shipped sketch bytecode in the same C++ VM, with the same limits
// as the VFD gallery. See docs/gallery-api.md for the build command.
#include <immanence.h>
#include "../../src/media/sketch_limits.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

struct Program {
    const uint8_t* bytecode;
    size_t size;
};
#include "../../src/media/sketch_programs.inc"

uint32_t hostMillis() {
    using namespace std::chrono;
    return static_cast<uint32_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

int main(int argc, char** argv) {
    if (argc > 2 || (argc == 2 && std::strcmp(argv[1], "--long") != 0)) {
        std::fputs("Usage: gallery-test [--long]\n", stderr);
        return 2;
    }
    const int frameCount = argc == 2 ? 3100 : 72;
    std::vector<uint8_t> arena(sketch_gallery::arenaBytes);
    for (size_t i = 0; i < std::size(programs); ++i) {
        auto vm = std::make_unique<pde::Vm>(arena.data(), arena.size());
        sketch_gallery::applyLimits(*vm);
        vm->now_ms = hostMillis;
        const Program& program = programs[i];
        if (!vm->load(program.bytecode, program.size)) {
            std::fprintf(stderr, "Program %zu failed to load: %s\n", i + 1, vm->fault_msg());
            return 1;
        }
        std::array<uint8_t, immanence::WIDTH * immanence::HEIGHT / 8> image{}, first{};
        bool lit = false, moving = false;
        for (int f = 0; f < frameCount; ++f) {
            if (!vm->next_frame()) {
                std::fprintf(stderr, "Program %zu stopped at frame %d: %s\n", i + 1, f + 1, vm->fault_msg());
                return 1;
            }
            immanence::to_1bit(vm->grey(), image.data(), true, true);
            if (f == 0) first = image;
            moving |= image != first;
            if (!lit) lit = std::any_of(image.begin(), image.end(), [](uint8_t b) { return b != 0; });
        }
        if (!lit || !moving) {
            std::fprintf(stderr, "Program %zu produced a blank or stationary picture\n", i + 1);
            return 1;
        }
    }
    std::printf("Passed %zu programs, %d monochrome frames each\n", std::size(programs), frameCount);
}
