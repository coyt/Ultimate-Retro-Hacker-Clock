// From the project root, compile and run this executable with a C++17 compiler:
// c++ -std=c++17 -Itests/scheduler/stubs -Isrc tests/scheduler/suite.cpp src/scheduler.cpp -o scheduler-test
#include "scheduler.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>

static uint32_t samples;
uint32_t esp_random() {
    ++samples;
    static uint32_t state = 0xf04761a3;
    state = state * 1664525U + 1013904223U;
    return state;
}

namespace {
constexpr int Clock = 0, Matrix = 1, Weather = 7, News = 8;
constexpr uint16_t bit(int frame) { return 1U << frame; }

ShowSettings fixed(uint32_t interval, uint32_t duration) {
    ShowSettings show;
    show.minDurationSec = 1;
    for (auto& timing : show.demos) {
        timing.randomInterval = false;
        timing.randomDuration = false;
        timing.intervalSec = interval;
        timing.durationSec = duration;
    }
    return show;
}

void sameScene(const cluster::Scene& actual, const cluster::Scene& expected) {
    assert(actual.kind == expected.kind);
    assert(actual.startedMs == expected.startedMs);
    assert(actual.seed == expected.seed);
    assert(actual.durationMs == expected.durationMs);
}

void holdSelectedPanels(uint32_t start) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(2, 2);
    show.masks[0] = bit(Clock) | bit(Weather) | bit(News);
    show.masks[1] = bit(Clock) | bit(Weather);
    show.masks[2] = bit(News);
    show.masks[3] = bit(Clock) | bit(Matrix);
    show.masks[4] = 0;
    scheduler.configure(show, start);
    assert(scheduler.scenes[2].kind == BlankFrame);
    assert(scheduler.scenes[4].kind == BlankFrame);

    show.forceFrame = Weather;
    scheduler.configure(show, start + 500);
    const auto firstHold = scheduler.scenes[0];
    assert(firstHold.kind == Weather && firstHold.startedMs == start + 500);
    assert(scheduler.scenes[1].kind == Weather);
    assert(scheduler.scenes[2].kind == BlankFrame);
    assert(scheduler.scenes[3].kind == Clock);
    scheduler.tick(show, start + 2000);
    assert(scheduler.scenes[2].kind == News);
    const auto normal = scheduler.scenes[3];
    assert(normal.kind == Matrix && normal.startedMs == start + 2000);
    assert(scheduler.scenes[4].kind == BlankFrame && scheduler.scenes[5].kind == Clock);

    show.font = 8;
    show.masks[1] = bit(Clock);   // Leave the preview group.
    show.masks[4] = bit(Weather); // Join the same group, even with Clock disabled.
    scheduler.configure(show, start + 2500);
    sameScene(scheduler.scenes[0], firstHold);
    sameScene(scheduler.scenes[3], normal);
    assert(scheduler.scenes[1].kind == Clock);
    assert(scheduler.scenes[4].kind == Weather && scheduler.scenes[4].startedMs == start + 2500);

    // Switch directly between held frames while one follower already plays scheduled News.
    show.forceFrame = News;
    scheduler.configure(show, start + 2750);
    for (int panel : {0, 2}) {
        assert(scheduler.scenes[panel].kind == News);
        assert(scheduler.scenes[panel].startedMs == start + 2750);
    }
    const auto heldNews = scheduler.scenes[2];
    sameScene(scheduler.scenes[3], normal);
    assert(scheduler.scenes[4].kind == Weather && scheduler.scenes[4].startedMs == start + 2750);
    scheduler.tick(show, start + 4000);
    assert(scheduler.scenes[3].kind == Clock);
    scheduler.tick(show, start + 6000);
    assert(scheduler.scenes[3].kind == Matrix);
    scheduler.tick(show, start + 18000);
    sameScene(scheduler.scenes[2], heldNews);
    assert(scheduler.scenes[0].kind == News);

    // Both panels already have eligible overdue demos at release.
    show.forceFrame = -1;
    scheduler.configure(show, start + 18500);
    assert(scheduler.scenes[0].kind == Weather && scheduler.scenes[2].kind == News);
    assert(scheduler.scenes[0].startedMs == start + 18500 && scheduler.scenes[2].startedMs == start + 18500);
}

void holdClock(uint32_t start) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(1, 1);
    show.masks[0] = bit(Clock) | bit(Matrix);
    show.masks[1] = bit(Matrix);
    scheduler.configure(show, start);
    scheduler.tick(show, start + 1000);
    assert(scheduler.scenes[0].kind == Matrix && scheduler.scenes[1].kind == Matrix);
    const auto running = scheduler.scenes[1];
    show.forceFrame = Clock;
    scheduler.configure(show, start + 1250);
    assert(scheduler.scenes[0].kind == Clock);
    sameScene(scheduler.scenes[1], running);
    scheduler.tick(show, start + 2000);
    assert(scheduler.scenes[1].kind == BlankFrame);
    scheduler.tick(show, start + 3000);
    assert(scheduler.scenes[0].kind == Clock && scheduler.scenes[1].kind == Matrix);
    show.forceFrame = -1;
    scheduler.configure(show, start + 3050);
    // The original Matrix window ended at 2000; its cooldown expired at 3000.
    assert(scheduler.scenes[0].kind == Matrix);
    assert(scheduler.scenes[0].startedMs == start + 3050);
}

void resumeInterrupted(uint32_t start) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(3, 4);
    show.masks[0] = bit(Clock) | bit(Matrix);
    scheduler.configure(show, start);
    scheduler.tick(show, start + 3000);
    const auto running = scheduler.scenes[0];
    assert(running.kind == Matrix);
    show.forceFrame = Clock;
    scheduler.configure(show, start + 3500);
    assert(scheduler.scenes[0].kind == Clock);
    show.forceFrame = -1;
    scheduler.configure(show, start + 5000);
    sameScene(scheduler.scenes[0], running);
    show.masks[0] = bit(Clock);
    scheduler.configure(show, start + 6000);
    assert(scheduler.scenes[0].kind == Clock);
    show.masks[0] |= bit(Matrix);
    scheduler.configure(show, start + 6500);
    sameScene(scheduler.scenes[0], running);
    scheduler.tick(show, start + 7000);
    assert(scheduler.scenes[0].kind == Clock);
    scheduler.tick(show, start + 9999);
    assert(scheduler.scenes[0].kind == Clock);
    scheduler.tick(show, start + 10000);
    assert(scheduler.scenes[0].kind == Matrix && scheduler.scenes[0].startedMs == start + 10000);
}

void remainingTimeSurvivesEdits(uint32_t start) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(10, 1);
    show.masks[0] |= bit(Matrix) | bit(News);
    show.demos[News-1].intervalSec = 60;
    scheduler.configure(show, start);
    show.forceFrame = Clock;
    scheduler.configure(show, start + 1000);
    show.forceFrame = News;
    scheduler.configure(show, start + 3000);
    auto held = scheduler.scenes[0];
    show.font = 10;
    scheduler.configure(show, start + 3500);
    sameScene(scheduler.scenes[0], held);
    show.forceFrame = -1;
    scheduler.configure(show, start + 4000);
    assert(scheduler.scenes[0].kind == Clock);
    show.masks[0] &= ~bit(Matrix);
    scheduler.configure(show, start + 4500);
    show.masks[0] |= bit(Matrix);
    scheduler.configure(show, start + 8000);
    scheduler.configure(show, start + 9500); // Repeated master assignment.
    scheduler.tick(show, start + 9999);
    assert(scheduler.scenes[0].kind == Clock);
    scheduler.tick(show, start + 10000);
    assert(scheduler.scenes[0].kind == Matrix);
    scheduler.tick(show, start + 11000);
    assert(scheduler.scenes[0].kind == Clock);
    // Shorten just News. Its first wait began at boot so it is immediately due.
    show.demos[News-1].intervalSec = 9;
    scheduler.configure(show, start + 14000);
    assert(scheduler.scenes[0].kind == News);
    scheduler.tick(show, start + 15000);
    assert(scheduler.scenes[0].kind == Clock);
    // Lengthen Matrix after 4s of cooldown. It still counts from the end at 11000.
    show.demos[Matrix-1].intervalSec = 12;
    scheduler.configure(show, start + 15500);
    scheduler.tick(show, start + 22999);
    assert(scheduler.scenes[0].kind == Clock);
    scheduler.tick(show, start + 23000);
    assert(scheduler.scenes[0].kind == Matrix);
}

void randomCountdownIsStable(uint32_t start) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(3, 2);
    show.masks[0] |= bit(Matrix);
    auto& t = show.demos[Matrix-1];
    t.randomInterval = true;
    t.intervalMinSec = 2;
    t.intervalMaxSec = 4;
    scheduler.configure(show, start);
    const uint32_t initialSamples = samples;
    // A UI save every 100ms used to restart waits; editing the inactive fixed
    // interval field should not reroll the active random interval either.
    for (uint32_t elapsed = 100; elapsed <= 4000; elapsed += 100) {
        t.intervalSec += 1;
        show.font = (show.font + 1) % 11;
        scheduler.configure(show, start + elapsed);
        if (scheduler.scenes[0].kind == Matrix) {
            assert(elapsed >= 2000 && elapsed % 1000 == 0);
            assert(scheduler.scenes[0].startedMs == start + elapsed);
            return;
        }
        assert(samples == initialSamples);
    }
    assert(false && "random interval was restarted by unrelated edits");
}

void multiWeekHold() {
    ShowScheduler scheduler;
    ShowSettings show = fixed(10, 2);
    show.masks[0] |= bit(News);
    show.forceFrame = Clock;
    scheduler.configure(show, 0);
    constexpr uint32_t oneDay = 24U * 3600 * 1000;
    for (uint32_t day = 1; day <= 80; ++day) {
        scheduler.tick(show, day * oneDay);
        assert(scheduler.scenes[0].kind == Clock);
    }
    show.forceFrame = -1;
    scheduler.configure(show, 80 * oneDay);
    assert(scheduler.scenes[0].kind == News);
}

void fairCollisions(uint32_t start, uint8_t groupFrame) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(1, 1);
    // After each shared visible window, the next local demo gets the intermission.
    show.masks[0] = (bit(DharmaFrame) - 1) | bit(groupFrame);
    show.masks[1] |= bit(groupFrame);
    scheduler.configure(show, start);
    scheduler.tick(show, start + 999);
    assert(scheduler.scenes[0].kind == Clock);
    constexpr uint32_t localDemos = DharmaFrame - 1;
    for (uint32_t step = 0; step < 2 * localDemos * 3; ++step) {
        const uint32_t cycle = step / 2;
        const uint32_t withinCycle = step % 2 == 0 ? 0 : cluster::GroupCueLeadMs + 1000;
        uint32_t now = start + 1000 + cycle * (2000 + cluster::GroupCueLeadMs) + withinCycle;
        scheduler.tick(show, now);
        if (step % 2 == 0) {
            assert(scheduler.scenes[0].kind == groupFrame);
            sameScene(scheduler.scenes[0], scheduler.scenes[1]);
        } else {
            assert(scheduler.scenes[0].kind == (step / 2) % localDemos + 1);
            assert(scheduler.scenes[1].kind == Clock);
        }
        assert(scheduler.scenes[0].startedMs == now);
        for (int panel = 2; panel < 6; ++panel) assert(scheduler.scenes[panel].kind == Clock);
    }
}

void coordinatedTakeover(uint32_t start, uint8_t groupFrame) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(1, 10);
    auto& recipe = show.demos[groupFrame - 1];
    recipe.intervalSec = 3;
    recipe.durationSec = 2;
    for (int i = 0; i < 6; ++i) show.masks[i] |= bit(groupFrame) | bit(Matrix);
    show.masks[4] &= ~bit(groupFrame);
    scheduler.configure(show, start);
    scheduler.tick(show, start + 1000);
    auto original = scheduler.scenes[0];
    auto observer = scheduler.scenes[4];
    assert(original.kind == Matrix && observer.kind == Matrix);
    scheduler.tick(show, start + 3000);
    auto event = scheduler.scenes[0];
    assert(event.kind == groupFrame && event.durationMs == 2000 && event.startedMs == start + 3000);
    for (int i : {1, 2, 3, 5}) sameScene(scheduler.scenes[i], event);
    sameScene(scheduler.scenes[4], observer);

    show.masks[4] |= bit(groupFrame);
    show.masks[0] &= ~bit(groupFrame);
    scheduler.configure(show, start + 3500);
    sameScene(scheduler.scenes[0], original);
    for (int i = 1; i < 6; ++i) sameScene(scheduler.scenes[i], event);
    show.masks[0] |= bit(groupFrame);
    scheduler.configure(show, start + 4000);
    for (const auto& s : scheduler.scenes) sameScene(s, event);
    scheduler.tick(show, start + 4999 + cluster::GroupCueLeadMs);
    for (const auto& s : scheduler.scenes) sameScene(s, event);
    scheduler.tick(show, start + 5000 + cluster::GroupCueLeadMs);
    sameScene(scheduler.scenes[0], original);
    sameScene(scheduler.scenes[4], observer);

    // Its next cooldown starts at the end of the shared event.
    scheduler.tick(show, start + 7999 + cluster::GroupCueLeadMs);
    sameScene(scheduler.scenes[0], original);
    scheduler.tick(show, start + 8000 + cluster::GroupCueLeadMs);
    assert(scheduler.scenes[0].kind == groupFrame && scheduler.scenes[0].startedMs == start + 8000 + cluster::GroupCueLeadMs);
    assert(scheduler.scenes[0].seed != event.seed);
}

void groupPreviewAndHolds(uint32_t start, uint8_t groupFrame) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(5, 2);
    show.masks[0] |= bit(groupFrame) | bit(Weather);
    show.masks[1] |= bit(groupFrame);
    show.forceFrame = groupFrame;
    scheduler.configure(show, start);
    const auto preview = scheduler.scenes[0];
    assert(preview.kind == groupFrame && preview.durationMs == 0);
    sameScene(scheduler.scenes[1], preview);
    assert(scheduler.scenes[2].kind == Clock);
    show.masks[2] |= bit(groupFrame);
    scheduler.configure(show, start + 26000);
    for (int i = 0; i < 3; ++i) sameScene(scheduler.scenes[i], preview);

    // A second preview switches immediately. An overlapping held position
    // defers a pending group start so the selected composition starts together.
    show.forceFrame = Weather;
    scheduler.configure(show, start + 27000);
    assert(scheduler.scenes[0].kind == Weather);
    assert(scheduler.scenes[1].kind == Clock && scheduler.scenes[2].kind == Clock);
    show.forceFrame = -1;
    scheduler.configure(show, start + 28000);
    auto event = scheduler.scenes[0];
    assert(event.kind == groupFrame && event.durationMs == 2000 && event.startedMs == start + 28000);
    for (int i = 1; i < 3; ++i) sameScene(scheduler.scenes[i], event);

    // Preview wins locally over an already running group.
    show.forceFrame = Weather;
    scheduler.configure(show, start + 28500);
    assert(scheduler.scenes[0].kind == Weather);
    sameScene(scheduler.scenes[1], event);
    show.forceFrame = -1;
    scheduler.configure(show, start + 29000);
    sameScene(scheduler.scenes[0], event);
    scheduler.tick(show, start + 30000 + cluster::GroupCueLeadMs);
    assert(scheduler.scenes[0].kind == Weather && scheduler.scenes[1].kind == Clock);
}

void slaveNeverOriginatesGroup(uint32_t start, uint8_t groupFrame) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(1, 2);
    for (auto& mask : show.masks) mask = bit(Clock) | bit(groupFrame) | bit(Matrix);
    show.forceFrame = groupFrame;
    scheduler.configure(show, start, false);
    for (auto& s : scheduler.scenes) assert(s.kind == Clock);
    scheduler.tick(show, start + 1000);
    for (auto& s : scheduler.scenes) assert(s.kind == Matrix);
    show.forceFrame = -1;
    scheduler.configure(show, start + 3000, false);
    for (auto& s : scheduler.scenes) assert(s.kind == Clock);
    scheduler.configure(show, start + 3200, true); // Reconfigure the unit as master.
    for (auto& s : scheduler.scenes) assert(s.kind == groupFrame);
    scheduler.configure(show, start + 3500, false);
    for (auto& s : scheduler.scenes) assert(s.kind == Clock);
}

void randomGroupUsesOneWindow(uint32_t start, uint8_t groupFrame) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(1, 2);
    for (auto& mask : show.masks) mask |= bit(groupFrame);
    auto& recipe = show.demos[groupFrame - 1];
    recipe.randomInterval = true;
    recipe.intervalMinSec = 1;
    recipe.intervalMaxSec = 4;
    recipe.randomDuration = true;
    recipe.durationMinSec = 3;
    recipe.durationMaxSec = 10;
    show.maxDurationSec = 6;
    const auto before = samples;
    scheduler.configure(show, start);
    assert(samples == before + 1); // One randomized wait, independent of panel count.
    for (int sec = 1; sec <= 4; ++sec) {
        scheduler.tick(show, start + sec * 1000);
        if (scheduler.scenes[0].kind != groupFrame) continue;
        const auto event = scheduler.scenes[0];
        assert(event.durationMs >= 3000 && event.durationMs <= 6000);
        for (const auto& s : scheduler.scenes) sameScene(s, event);
        assert(samples == before + 4); // Shared duration, seed and upcoming cooldown.
        show.maxDurationSec = 2;
        scheduler.configure(show, event.startedMs + 500);
        for (const auto& s : scheduler.scenes) {
            assert(s.durationMs == 2000 && s.seed == event.seed && s.startedMs == event.startedMs);
        }
        scheduler.tick(show, event.startedMs + 2000 + cluster::GroupCueLeadMs - 1);
        for (const auto& s : scheduler.scenes) assert(s.kind == groupFrame);
        scheduler.tick(show, event.startedMs + 2000 + cluster::GroupCueLeadMs);
        for (const auto& s : scheduler.scenes) assert(s.kind == Clock);
        return;
    }
    assert(false && "shared randomized event missed its window");
}
void overlappingGroups(uint32_t start) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(1, 2);
    show.masks[0] |= bit(DharmaFrame) | bit(WoprCommandFrame);
    show.masks[1] |= bit(DharmaFrame);
    show.masks[2] |= bit(WoprCommandFrame);
    scheduler.configure(show, start);
    uint32_t now = start + 1000;
    for (int turn = 0; turn < 6; ++turn) {
        scheduler.tick(show, now);
        const uint8_t expected = turn % 2 ? WoprCommandFrame : DharmaFrame;
        const int participant = turn % 2 ? 2 : 1;
        const auto event = scheduler.scenes[0];
        assert(event.kind == expected && event.startedMs == now && event.durationMs == 2000);
        sameScene(scheduler.scenes[participant], event);
        assert(scheduler.scenes[3 - participant].kind == Clock);
        scheduler.tick(show, now + 500);
        sameScene(scheduler.scenes[0], event);
        // A long loop gap puts both groups past their intervals. Keep
        // alternating even when they are simultaneously overdue.
        now += 10000;
        scheduler.tick(show, now);
        for (const auto& scene : scheduler.scenes) assert(scene.kind == Clock);
        now += 1;
    }
}

void disjointGroupsAndMatrixEdit(uint32_t start) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(1, 3);
    show.masks[0] |= bit(DharmaFrame);
    show.masks[1] |= bit(WoprCommandFrame);
    show.demos[WoprCommandFrame - 1].intervalSec = 2;
    show.demos[WoprCommandFrame - 1].durationSec = 6;
    scheduler.configure(show, start);
    scheduler.tick(show, start + 1000);
    const auto dharma = scheduler.scenes[0];
    assert(dharma.kind == DharmaFrame && scheduler.scenes[1].kind == Clock);
    scheduler.tick(show, start + 2000);
    const auto command = scheduler.scenes[1];
    assert(command.kind == WoprCommandFrame && command.seed != dharma.seed);
    sameScene(scheduler.scenes[0], dharma);
    show.masks[0] |= bit(WoprCommandFrame);
    scheduler.configure(show, start + 2500);
    sameScene(scheduler.scenes[0], dharma);
    sameScene(scheduler.scenes[1], command);
    scheduler.tick(show, start + 4000 + cluster::GroupCueLeadMs);
    sameScene(scheduler.scenes[0], command); // Join the later cue in progress.
    sameScene(scheduler.scenes[1], command);
    scheduler.tick(show, start + 8000 + cluster::GroupCueLeadMs);
    scheduler.tick(show, start + 8001 + cluster::GroupCueLeadMs);
    assert(scheduler.scenes[0].kind == DharmaFrame && scheduler.scenes[1].kind == Clock);
}

void saturatedGroupsLeaveLocalAirtime(uint32_t start) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(1, 10);
    show.masks[0] |= bit(DharmaFrame) | bit(WoprCommandFrame) | bit(Matrix);
    scheduler.configure(show, start);
    uint32_t now = start + 1000;
    for (int turn = 0; turn < 6; ++turn) {
        scheduler.tick(show, now);
        const uint8_t group = turn % 2 ? WoprCommandFrame : DharmaFrame;
        assert(scheduler.scenes[0].kind == group);
        now += 10000 + cluster::GroupCueLeadMs;
        scheduler.tick(show, now);
        const auto intermission = scheduler.scenes[0];
        assert(intermission.kind == Matrix);
        scheduler.tick(show, now + 1);
        sameScene(scheduler.scenes[0], intermission);
        scheduler.tick(show, now + 999);
        sameScene(scheduler.scenes[0], intermission);
        now += 1000;
    }
}

void exclusiveGroupHolds(uint32_t start) {
    ShowScheduler scheduler;
    ShowSettings show = fixed(3, 2);
    show.masks[0] |= bit(DharmaFrame) | bit(WoprCommandFrame);
    show.masks[1] |= bit(DharmaFrame);
    show.masks[2] |= bit(WoprCommandFrame);
    show.forceFrame = DharmaFrame;
    scheduler.configure(show, start);
    sameScene(scheduler.scenes[0], scheduler.scenes[1]);
    assert(scheduler.scenes[0].kind == DharmaFrame && scheduler.scenes[2].kind == Clock);
    show.forceFrame = WoprCommandFrame;
    scheduler.configure(show, start + 1000);
    const auto command = scheduler.scenes[0];
    assert(command.kind == WoprCommandFrame && command.durationMs == 0 && command.startedMs == start + 1000);
    sameScene(scheduler.scenes[2], command);
    assert(scheduler.scenes[1].kind == Clock);
    scheduler.tick(show, start + 9000);
    sameScene(scheduler.scenes[0], command);
    assert(scheduler.scenes[1].kind == Clock); // A timed DHARMA needs its whole group.
    show.masks[1] |= bit(WoprCommandFrame);
    scheduler.configure(show, start + 9500);
    sameScene(scheduler.scenes[1], command);
    show.forceFrame = -1;
    scheduler.configure(show, start + 10000);
    assert(scheduler.scenes[0].kind == DharmaFrame && scheduler.scenes[0].durationMs == 2000);
    sameScene(scheduler.scenes[1], scheduler.scenes[0]);
    assert(scheduler.scenes[2].kind == Clock);
}
} // namespace

int main() {
    for (uint32_t start : {0U, UINT32_MAX - 2450U}) {
        holdSelectedPanels(start);
        holdClock(start);
        resumeInterrupted(start);
        remainingTimeSurvivesEdits(start);
        randomCountdownIsStable(start);
        for (uint8_t groupFrame : {DharmaFrame, WoprCommandFrame}) {
            fairCollisions(start, groupFrame);
            coordinatedTakeover(start, groupFrame);
            groupPreviewAndHolds(start, groupFrame);
            slaveNeverOriginatesGroup(start, groupFrame);
            randomGroupUsesOneWindow(start, groupFrame);
        }
        overlappingGroups(start);
        disjointGroupsAndMatrixEdit(start);
        saturatedGroupsLeaveLocalAirtime(start);
        exclusiveGroupHolds(start);
    }
    multiWeekHold();
    std::puts("PASS scheduler: shared DHARMA and WOPR timing, overlap arbitration, disjoint groups, switches, late joins, slave holdover, independent cooldowns, wrap and 80-day uptime");
}
