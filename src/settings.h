#pragma once

#include <Arduino.h>
#include <cJSON.h>

enum class Role { Standalone, Master, Slave };

constexpr uint8_t DharmaFrame = 9;
constexpr uint8_t WoprCommandFrame = 10;
constexpr uint8_t DemoCount = WoprCommandFrame;
constexpr uint8_t FrameCount = DemoCount + 1;  // Includes the base clock at zero.
constexpr uint8_t BlankFrame = FrameCount;
constexpr uint8_t TickerCount = 10;
constexpr uint8_t TickerDisplayNameMax = 24;
constexpr size_t ConfigJsonMaxBytes = 8192;

struct TickerEntry {
    char symbol[17] = {};
    bool enabled = false;
    char displayName[TickerDisplayNameMax + 1] = {};  // Optional printable ASCII label; quotes are still fetched by symbol.
};

struct DemoTiming {
    bool randomInterval = true;
    bool randomDuration = true;
    uint32_t intervalSec = 300;
    uint32_t intervalMinSec = 180;
    uint32_t intervalMaxSec = 600;
    uint32_t durationSec = 15;
    uint32_t durationMinSec = 8;
    uint32_t durationMaxSec = 25;
};

struct ShowSettings {
    String timezone = "EST5EDT,M3.2.0/2,M11.1.0/2";
    String galleryUrl;  // Empty selects the built-in collection.
    String weatherLocation = "Riverview, Florida, USA";
    TickerEntry marketTickers[TickerCount] = {{"^GSPC", true}, {"AVEX", true}};
    TickerEntry cryptoTickers[TickerCount] = {{"BTC", true}, {"ETH", true}};
    uint8_t font = 0;
    bool hour12 = false;
    bool slaveNtp = false;
    int8_t forceFrame = -1;  // -1 follows the schedule, otherwise pins an enabled frame on matching slots.
    uint16_t masks[6] = {1, 1, 1, 1, 1, 1};
    uint32_t minDurationSec = 5;
    uint32_t maxDurationSec = 60;
    DemoTiming demos[DemoCount];  // Indexed by frame kind minus one.
};

struct UnitSettings {
    Role role = Role::Standalone;
    String ssid;
    String password;
    String otaPassword;
    String masterIp;
    String slaveIps[5];  // HH:MM:SS positions 2 through 6.
    ShowSettings show;
    ShowSettings assignedShow;  // Last complete snapshot from configured master.
    uint8_t slot = 0;           // 0 unassigned, 2..6 assigned to this slave.
};

const char* roleName(Role role);

// Missing configuration yields defaults. Errors also leave defaults available.
bool loadSettings(UnitSettings& settings, String& error);
// A JSON blob in NVS is the commit unit. Reads also migrate 2.0 JSON strings.
bool saveSettings(const UnitSettings& settings, String& error);

// UI GET projection omits all secrets.
String configJson(const UnitSettings& settings);
// On failure, the supplied settings remain unchanged. Does not write flash.
bool applyConfigJson(const String& json, UnitSettings& settings, String& error);

// Caller owns the returned cJSON tree. The decoder requires a complete snapshot.
cJSON* showToJson(const ShowSettings& show);
bool showFromJson(const cJSON* json, ShowSettings& show, String& error);

// Parse exactly length bytes with a bound on nesting and allocation. Length
// excludes any terminating NUL; the input need not be NUL-terminated.
cJSON* parseBoundedJson(const char* text, size_t length, String& error);

