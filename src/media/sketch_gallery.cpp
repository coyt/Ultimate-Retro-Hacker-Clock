#include "sketch_gallery.h"
#include "sketch_limits.h"
#include "../panel.h"
#include <immanence.h>
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <new>

namespace {
struct Program {
    const uint8_t* bytecode;
    size_t size;
};
#include "sketch_programs.inc"

// The PDE sources lay their portrait composition out on the VM's landscape
// surface. Each source row maps to one physical panel column.
constexpr int stride = immanence::WIDTH / 8;
constexpr int pictureTop = (panel::Height - immanence::WIDTH) / 2;
static_assert(immanence::HEIGHT == panel::Width && stride * 8 == immanence::WIDTH);

struct Request {
    uint32_t generation;
    uint32_t seed;
};
struct Frame {
    uint32_t generation;
    uint8_t pixels[stride * immanence::HEIGHT];
};
struct WorkingSet {
    uint8_t arena[sketch_gallery::arenaBytes];
    pde::Vm vm{arena, sizeof(arena)};
    Frame frame;
};

QueueHandle_t requests = nullptr;
QueueHandle_t frames = nullptr;

// The worker owns the VM and scratch frame. FreeRTOS copies finished, packed
// frames to the single-entry queue so rendering never reads a partial frame.
void run(void*) {
    WorkingSet* work = nullptr;
    uint32_t activeGeneration = 0;
    bool loaded = false;
    for (;;) {
        Request req;
        if (xQueueReceive(requests, &req, work ? pdMS_TO_TICKS(1800) : portMAX_DELAY) != pdTRUE) {
            work->~WorkingSet();
            heap_caps_free(work);
            work = nullptr;
            activeGeneration = 0;
            continue;
        }
        if (activeGeneration != req.generation || !work) {
            // A new VM also resets Processing's style, matrix stack and fault
            // state. Those belong to the previous piece even if bytecode reloads.
            if (work) {
                work->~WorkingSet();
                heap_caps_free(work);
                work = nullptr;
            }
            void* memory = heap_caps_malloc(sizeof(WorkingSet), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!memory) {
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
            work = new(memory) WorkingSet;
            sketch_gallery::applyLimits(work->vm);
            work->vm.now_ms = []() -> uint32_t { return millis(); };
            work->vm.yield = [] { vTaskDelay(1); };
            const Program& p = programs[req.seed % (sizeof(programs) / sizeof(programs[0]))];
            loaded = work->vm.load(p.bytecode, p.size);
            activeGeneration = req.generation;
            if (!loaded) Serial.printf("Immanence sketch load: %s\n", work->vm.fault_msg());
        }
        if (!loaded) continue;
        if (!work->vm.next_frame()) {
            loaded = false;
            if (work->vm.fault() != pde::Fault::None) {
                Serial.printf("Immanence sketch render: %s\n", work->vm.fault_msg());
                // A fault after the first successful frame should also switch
                // to the local fallback. A naturally finished still keeps its frame.
                work->frame.generation = 0;
                xQueueOverwrite(frames, &work->frame);
            }
            continue;
        }
        work->frame.generation = req.generation;
        immanence::to_1bit(work->vm.grey(), work->frame.pixels, true, true);
        xQueueOverwrite(frames, &work->frame);
    }
}

bool startWorker() {
    static bool running = false;
    static bool tried = false;
    static uint32_t lastTry = 0;
    if (running) return true;
    if (tried && millis() - lastTry < 30000) return false;
    tried = true;
    lastTry = millis();
    requests = xQueueCreate(1, sizeof(Request));
    frames = xQueueCreate(1, sizeof(Frame));
    if (requests && frames && xTaskCreate(run, "vfd-sketch", 16384, nullptr, 1, nullptr) == pdPASS) {
        running = true;
        return true;
    }
    if (requests) vQueueDelete(requests);
    if (frames) vQueueDelete(frames);
    requests = frames = nullptr;
    return false;
}
}

bool sketch_gallery::draw(uint32_t elapsedMs, uint32_t seed) {
    if (!startWorker()) return false;
    static Request req{};
    static uint32_t previousElapsed = 0, lastRequest = 0;
    static Frame displayed{};
    const bool newScene = !req.generation || seed != req.seed || elapsedMs < previousElapsed;
    previousElapsed = elapsedMs;
    if (newScene) {
        if (++req.generation == 0) req.generation = 1;
        req.seed = seed;
    }
    if (newScene || millis() - lastRequest >= 64) {
        xQueueOverwrite(requests, &req);
        lastRequest = millis();
    }
    xQueueReceive(frames, &displayed, 0);
    if (displayed.generation != req.generation) return false;
    for (int x = 0; x < panel::Width; ++x) {
        const uint8_t* row = displayed.pixels + x * stride;
        for (int y = 0; y < immanence::WIDTH; ++y) {
            if (row[y >> 3] & (0x80 >> (y & 7)))
                panel::pixel(x, pictureTop + immanence::WIDTH - 1 - y);
        }
    }
    return true;
}
