#pragma once

#include "settings.h"

namespace cluster {

constexpr uint32_t GroupCueLeadMs = 250;  // Time to distribute a cue before its first visible frame.
constexpr uint32_t DharmaCueLeadMs = GroupCueLeadMs;

// startedMs is in this ESP32's millis() domain, including on a slave.
struct Scene {
    uint8_t kind = 0;          // Current scene code (see docs/cluster.md).
    uint32_t startedMs = 0;
    uint32_t seed = 0;
    uint32_t durationMs = 0;   // Visible length of a group event; zero for a continuous preview.
};

// Call after load and after a successful local configuration edit.
void configure(const UnitSettings& cfg);
// Called on the Arduino loop thread. For a master, scenes contains the six
// independently scheduled positions in HHMMSS order.
void tick(bool lanUp, UnitSettings& cfg, const Scene scenes[6]);
// A false result requests local holdover using the persisted assignment.
bool slaveScene(Scene& out);
bool masterOnline();
bool peerOnline(uint8_t slot);  // Physical positions 2 through 6.
bool peerSynced(uint8_t slot);
bool consumeAssignmentChange();

}  // namespace cluster
