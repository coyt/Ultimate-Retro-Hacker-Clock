#pragma once

#include "settings.h"
#include "cluster.h"

// Runs on the master for all six positions, or locally during standalone/holdover.
class ShowScheduler {
public:
    void configure(const ShowSettings& show, uint32_t now, bool coordinateGroup = true);
    void tick(const ShowSettings& show, uint32_t now);
    cluster::Scene scenes[6]{};

private:
    struct Timers {
        // Each countdown starts at boot or at the end of this demo's last run.
        // Sampling its interval separately lets edits preserve time already elapsed.
        uint64_t cooldownFrom[DemoCount]{};
        uint32_t intervalMs[DemoCount]{};
        cluster::Scene scheduled{};
        uint64_t startedAt = 0;
        uint64_t localTurnUntil = 0;
        uint32_t durationMs = 0;
        uint8_t lastChoice = DemoCount - 1;
        uint8_t lastGroup = 0;
        int8_t held = -1;
    } timers[6];
    // Participants in a group share a cue, seed and visible duration. Each
    // group has its own cooldown even when the two recipes share panels.
    struct GroupTimer {
        explicit GroupTimer(uint8_t kind) : frame(kind) {}
        uint8_t frame;
        uint8_t positions = 0;
        uint64_t cooldownFrom = 0;
        uint32_t intervalMs = 0;
        uint64_t visibleAt = 0;
        uint32_t durationMs = 0;
        cluster::Scene scheduled{};
    };
    static constexpr uint8_t GroupCount = 2;
    GroupTimer groups[GroupCount] = {GroupTimer(DharmaFrame), GroupTimer(WoprCommandFrame)};
    uint8_t nextGroup = 0;
    uint8_t heldPositions = 0;
    cluster::Scene groupPreview{};
    void updateGroups(const ShowSettings& show, uint32_t now, uint64_t time);
    bool coordinateGroup = false;
    DemoTiming previous[DemoCount];
    uint64_t uptime = 0;
    uint64_t extendMillis(uint32_t now);
    bool initialized = false;
};
