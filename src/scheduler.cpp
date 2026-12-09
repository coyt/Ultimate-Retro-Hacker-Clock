#include "scheduler.h"
#include <esp_random.h>

namespace {
uint32_t seconds(bool vary, uint32_t fixed, uint32_t lo, uint32_t hi) {
    return vary ? lo + esp_random() % (hi - lo + 1) : fixed;
}

uint32_t intervalMs(const DemoTiming& t) {
    return 1000U * seconds(t.randomInterval, t.intervalSec, t.intervalMinSec, t.intervalMaxSec);
}

uint32_t durationMs(const DemoTiming& t) {
    return 1000U * seconds(t.randomDuration, t.durationSec, t.durationMinSec, t.durationMaxSec);
}

uint32_t boundedDurationMs(uint32_t duration, const ShowSettings& show) {
    return constrain(duration, show.minDurationSec * 1000U, show.maxDurationSec * 1000U);
}

bool intervalChanged(const DemoTiming& a, const DemoTiming& b) {
    if (a.randomInterval != b.randomInterval) return true;
    if (!b.randomInterval) return a.intervalSec != b.intervalSec;
    return a.intervalMinSec != b.intervalMinSec || a.intervalMaxSec != b.intervalMaxSec;
}

void setBase(cluster::Scene& scene, uint16_t mask, uint32_t now) {
    const uint8_t base = (mask & 1) ? 0 : BlankFrame;
    if (scene.kind != base) scene = {base, now, 0, 0};
}

bool sharedFrame(int frame) {
    return frame == DharmaFrame || frame == WoprCommandFrame;
}
}

// A masked or held demo can remain overdue for weeks. Keep full elapsed time
// while the regular loop samples the wrapping 32-bit millis() counter.
uint64_t ShowScheduler::extendMillis(uint32_t now) {
    uptime += static_cast<uint32_t>(now - static_cast<uint32_t>(uptime));
    return uptime;
}

void ShowScheduler::configure(const ShowSettings& show, uint32_t now, bool allowGroup) {
    const uint64_t time = extendMillis(now);
    coordinateGroup = allowGroup;
    for (auto& group : groups) {
        const int d = group.frame - 1;
        const auto& recipe = show.demos[d];
        group.positions = 0;
        for (int i = 0; i < 6; ++i)
            if (show.masks[i] & (1U << group.frame)) group.positions |= 1U << i;
        if (!initialized) group.cooldownFrom = time;
        if (!initialized || intervalChanged(previous[d], recipe)) group.intervalMs = intervalMs(recipe);
        if (!allowGroup) group.scheduled = {};
        if (group.scheduled.kind && time < group.cooldownFrom) {
            group.scheduled.durationMs = boundedDurationMs(group.durationMs, show);
            group.cooldownFrom = group.visibleAt + group.scheduled.durationMs;
        }
    }
    if (!allowGroup || show.forceFrame != groupPreview.kind) groupPreview = {};
    heldPositions = 0;
    for (int i = 0; i < 6; ++i) {
        auto& s = scenes[i];
        auto& t = timers[i];
        const uint16_t mask = show.masks[i];
        const bool canHold = show.forceFrame >= 0 && (allowGroup || !sharedFrame(show.forceFrame));
        const int8_t held = canHold && (mask & (1U << show.forceFrame)) ? show.forceFrame : -1;
        if (held >= 0) heldPositions |= 1U << i;
        for (int d = 0; d < DemoCount; ++d) {
            if (sharedFrame(d + 1)) continue;
            if (!initialized) t.cooldownFrom[d] = time;
            if (!initialized || intervalChanged(previous[d], show.demos[d]))
                t.intervalMs[d] = intervalMs(show.demos[d]);
        }
        if (t.scheduled.kind) {
            auto& end = t.cooldownFrom[t.scheduled.kind - 1];
            if (time < end) {
                end = t.startedAt + boundedDurationMs(t.durationMs, show);
            }
        }
        if (held >= 0) {
            if (sharedFrame(held)) {
                if (!groupPreview.kind) groupPreview = {static_cast<uint8_t>(held), now, esp_random(), 0};
            } else if (t.held != held) {
                s = {static_cast<uint8_t>(held), now, esp_random()};
            }
        }
        t.held = held;
    }
    for (int d = 0; d < DemoCount; ++d) previous[d] = show.demos[d];
    initialized = true;
    tick(show, now);
}

void ShowScheduler::updateGroups(const ShowSettings& show, uint32_t now, uint64_t time) {
    if (!coordinateGroup) return;
    uint8_t occupied = heldPositions;
    uint8_t deferred[GroupCount]{};
    // Two heavily scheduled groups can otherwise alternate forever, leaving
    // a local demo visible for only a single loop iteration after each one.
    for (int i = 0; i < 6; ++i) {
        auto& timer = timers[i];
        if (time >= timer.localTurnUntil) continue;
        const auto local = timer.scheduled.kind;
        if (!local || scenes[i].kind != local || !(show.masks[i] & (1U << local))) {
            timer.localTurnUntil = 0;
            continue;
        }
        const auto localEnd = timer.cooldownFrom[local - 1];
        if (localEnd < timer.localTurnUntil) timer.localTurnUntil = localEnd;
        if (time < timer.localTurnUntil) {
            for (uint8_t g = 0; g < GroupCount; ++g)
                if (groups[g].frame != timer.lastGroup) deferred[g] |= 1U << i;
        }
    }
    for (auto& group : groups) {
        if (!group.scheduled.kind) continue;
        // Reserve this pass even at expiry so local scenes can resume.
        occupied |= group.positions;
        if (time < group.cooldownFrom) continue;
        group.scheduled = {};
        for (int i = 0; i < 6; ++i) {
            if (group.positions & (1U << i)) {
                timers[i].localTurnUntil = group.cooldownFrom + group.intervalMs;
                timers[i].lastGroup = group.frame;
            }
        }
    }
    const uint8_t first = nextGroup;
    for (uint8_t offset = 0; offset < GroupCount; ++offset) {
        const uint8_t index = (first + offset) % GroupCount;
        auto& group = groups[index];
        if (!group.positions || ((occupied | deferred[index]) & group.positions) || group.scheduled.kind) continue;
        if (time < group.cooldownFrom + group.intervalMs) continue;
        const auto& recipe = show.demos[group.frame - 1];
        group.visibleAt = time + cluster::GroupCueLeadMs;
        group.durationMs = durationMs(recipe);
        group.scheduled = {group.frame, now, esp_random(), boundedDurationMs(group.durationMs, show)};
        group.cooldownFrom = group.visibleAt + group.scheduled.durationMs;
        group.intervalMs = intervalMs(recipe);
        occupied |= group.positions;
        nextGroup = (index + 1) % GroupCount;
    }
}

void ShowScheduler::tick(const ShowSettings& show, uint32_t now) {
    const uint64_t time = extendMillis(now);
    updateGroups(show, now, time);
    for (int i = 0; i < 6; ++i) {
        auto& t = timers[i];
        auto& s = scenes[i];
        const uint16_t mask = show.masks[i];
        if (t.scheduled.kind && time >= t.cooldownFrom[t.scheduled.kind - 1])
            t.scheduled.kind = 0;
        if (t.held >= 0) {
            if (sharedFrame(t.held)) s = groupPreview;
            continue;
        }
        // A matrix edit can add an overlap between already running groups.
        // Finish the earlier cue on that digit, then join the newer in phase.
        const GroupTimer* active = nullptr;
        for (const auto& group : groups)
            if (group.scheduled.kind && (group.positions & (1U << i)) &&
                (!active || group.visibleAt < active->visibleAt)) active = &group;
        if (active) {
            s = active->scheduled;
            continue;
        }
        if (t.scheduled.kind && (mask & (1U << t.scheduled.kind))) {
            s = t.scheduled;
            continue;
        }
        setBase(s, mask, now);
        // Rotate equal/overdue candidates so a long-running demo never starves the others.
        for (int step = 1; step <= DemoCount; ++step) {
            const int d = (t.lastChoice + step) % DemoCount;
            if (sharedFrame(d + 1) || !(mask & (1U << (d + 1))) || time < t.cooldownFrom[d] + t.intervalMs[d]) continue;
            const DemoTiming& recipe = show.demos[d];
            t.lastChoice = d;
            t.startedAt = time;
            t.durationMs = durationMs(recipe);
            t.cooldownFrom[d] = time + boundedDurationMs(t.durationMs, show);
            t.intervalMs[d] = intervalMs(recipe);
            t.scheduled = {static_cast<uint8_t>(d + 1), now, esp_random()};
            s = t.scheduled;
            break;
        }
    }
}
