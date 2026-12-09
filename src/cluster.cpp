#include "cluster.h"

#include <esp_random.h>
#include <fcntl.h>
#include <lwip/inet.h>
#include <lwip/sockets.h>
#include <math.h>
#include <memory>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

namespace cluster {
namespace {

constexpr uint16_t PORT = 45260;
constexpr uint32_t HEARTBEAT_MS = 500;
constexpr uint32_t RETRY_MS = 850;
constexpr uint32_t HELLO_MS = 1500;
constexpr uint32_t EXPIRE_MS = 5500;
constexpr size_t PACKET_LIMIT = 3072;
constexpr size_t LAN_PAYLOAD = 1472;  // IPv4 UDP payload for a 1500-byte MTU.
enum class Format : uint8_t { V20, V21, V23, V24 };
constexpr uint8_t SECTION_COUNT = 7;
constexpr uint32_t SECTION_GAP_MS = 12;
constexpr char const* SECTION_NAMES[SECTION_COUNT] = {"base", "timings1", "timings2", "tickers", "names", "dharma", "woprCommand"};
constexpr uint8_t sectionCount(Format format) {
    return format == Format::V24 ? SECTION_COUNT : format == Format::V23 ? 6 : format == Format::V21 ? 4 : 0;
}
constexpr uint8_t blankCode(Format format) {
    return format == Format::V24 ? BlankFrame : format == Format::V23 ? 10 : format == Format::V21 ? 9 : 6;
}
bool usesGroupCue(uint32_t kind) {
    return kind == DharmaFrame || kind == WoprCommandFrame;
}
constexpr int64_t EARLIEST_MS = 1704067200000LL;  // 2024-01-01 UTC
constexpr int64_t LATEST_MS = 4102444800000LL;    // 2100-01-01 UTC

struct Peer {
    uint32_t client = 0;
    uint32_t seen = 0;
    uint32_t applied = 0;
    uint32_t configAt = 0;
    bool configSent = false;
    Format format = Format::V20;
    uint8_t nextSection = 0;
    uint32_t stateAt = 0;
    Scene lastScene;
    bool stateSent = false;
};

int udp = -1;
bool triedBind = false;
uint32_t lastBind = 0;
uint32_t identity = 0;   // Fresh per role/network session.
Role role = Role::Standalone;
in_addr_t masterAddress = 0;
in_addr_t peerAddresses[5] = {};
Peer peers[5];
uint32_t revision = 1;
uint32_t stateSequence = 0;
struct Snapshot {
    String section[SECTION_COUNT];
    String legacy;
    String previousBase;
    String v23Base;
    bool clockEnabled[6] = {};
};
Snapshot cached;
bool snapshotPending = false;
uint32_t snapshotAttempt = 0;
char packet[PACKET_LIMIT + 1];

struct JsonDeleter {
    void operator()(cJSON* json) const { cJSON_Delete(json); }
};
using Json = std::unique_ptr<cJSON, JsonDeleter>;

struct PendingConfig {
    uint32_t revision = 0;
    uint8_t slot = 0;
    Json section[SECTION_COUNT];
};

struct SlaveState {
    uint32_t master = 0;
    Format format = Format::V20;
    bool calibrated = false;
    uint32_t masterToLocal = 0;
    uint32_t bestRtt = 0;
    uint32_t calibratedAt = 0;
    PendingConfig pending;
    uint32_t challenge = 0;
    bool helloSent = false;
    uint32_t helloAt = 0;
    uint32_t seen = 0;
    uint32_t acceptedRevision = 0;
    uint32_t lastSequence = 0;
    uint32_t stateAt = 0;
    uint32_t sceneStamp = 0;
    uint32_t clockSetAt = 0;
    bool clockSet = false;
    uint32_t pathMs = 0;
    bool hasState = false;
    Scene scene;
};
SlaveState slave;
bool assignmentChanged = false;

uint32_t nonce() {
    uint32_t n = esp_random();
    return n ? n : 1;
}

uint32_t next(uint32_t n) {
    return (n == UINT32_MAX) ? 1 : n + 1;
}

bool newer(uint32_t n, uint32_t old) {
    // At these rates adjacent datagrams are always fewer than 2^31 apart.
    return static_cast<int32_t>(n - old) > 0;
}

bool sameScene(const Scene& a, const Scene& b) {
    return a.kind == b.kind && a.seed == b.seed && a.startedMs == b.startedMs && a.durationMs == b.durationMs;
}

bool encode(const cJSON* tree, String& out) {
    char* bytes = tree ? cJSON_PrintUnformatted(tree) : nullptr;
    if (!bytes) return false;
    out = bytes;
    const bool ok = out.length() == strlen(bytes);
    cJSON_free(bytes);
    return ok;
}

bool add(cJSON* object, const char* key, Json item) {
    if (!item || !(key ? cJSON_AddItemToObject(object, key, item.get())
                       : cJSON_AddItemToArray(object, item.get()))) return false;
    item.release();
    return true;
}

// Build a V2.0-compatible projection for a panel that has not received OTA yet.
bool legacySnapshot(const cJSON* show, const ShowSettings& settings, String& out) {
    Json legacy(cJSON_CreateObject()), timings(cJSON_CreateArray()), masks(cJSON_CreateArray());
    if (!legacy || !timings || !masks) return false;
    for (const char* key : {"timezone", "galleryUrl", "slaveNtp", "minDurationSec", "maxDurationSec"}) {
        if (!add(legacy.get(), key, Json(cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(show,key), true)))) return false;
    }
    if (!cJSON_AddNumberToObject(legacy.get(), "font", settings.font < 8 ? settings.font : 0)) return false;
    for (auto mask : settings.masks) {
        if (!add(masks.get(), nullptr, Json(cJSON_CreateNumber(mask & 63)))) return false;
    }
    const auto* demos = cJSON_GetObjectItemCaseSensitive(show, "demos");
    for (int i = 0; i < 5; ++i) {
        if (!add(timings.get(), nullptr, Json(cJSON_Duplicate(cJSON_GetArrayItem(demos, i), true)))) return false;
    }
    return add(legacy.get(), "demos", std::move(timings)) && add(legacy.get(), "masks", std::move(masks)) &&
           encode(legacy.get(), out);
}

bool buildSnapshot(const ShowSettings& settings, Snapshot& out) {
    Json base(showToJson(settings));
    if (!base || !legacySnapshot(base.get(), settings, out.legacy)) return false;
    for (int i = 0; i < 6; ++i) out.clockEnabled[i] = settings.masks[i] & 1;
    Json tickers(cJSON_CreateObject()), names(cJSON_CreateObject());
    if (!tickers || !names) return false;
    for (const char* key : {"marketTickers", "cryptoTickers"}) {
        Json rows(cJSON_DetachItemFromObjectCaseSensitive(base.get(), key)), labels(cJSON_CreateArray());
        if (!rows || !labels) return false;
        for (auto* row = rows->child; row; row = row->next) {
            if (!add(labels.get(), nullptr, Json(cJSON_DetachItemFromObjectCaseSensitive(row, "displayName")))) return false;
        }
        if (!add(tickers.get(), key, std::move(rows)) || !add(names.get(), key, std::move(labels))) return false;
    }
    Json timings(cJSON_DetachItemFromObjectCaseSensitive(base.get(), "demos")), last(cJSON_CreateArray());
    static_assert(DemoCount == 10, "Review the section layout when adding more demos");
    if (!timings || !last || cJSON_GetArraySize(timings.get()) != DemoCount) return false;
    Json woprCommand(cJSON_DetachItemFromArray(timings.get(), WoprCommandFrame - 1));
    Json dharma(cJSON_DetachItemFromArray(timings.get(), DharmaFrame - 1));
    while (cJSON_GetArraySize(timings.get()) > 4) {
        if (!add(last.get(), nullptr, Json(cJSON_DetachItemFromArray(timings.get(), 4)))) return false;
    }
    if (!encode(base.get(), out.section[0]) || !encode(timings.get(), out.section[1]) ||
        !encode(last.get(), out.section[2]) || !encode(tickers.get(), out.section[3]) ||
        !encode(names.get(), out.section[4]) || !encode(dharma.get(), out.section[5]) ||
        !encode(woprCommand.get(), out.section[6])) return false;
    cJSON* masks = cJSON_GetObjectItemCaseSensitive(base.get(), "masks");
    cJSON* hold = cJSON_GetObjectItemCaseSensitive(base.get(), "forceFrame");
    for (int i = 0; i < 6; ++i) cJSON_SetNumberValue(cJSON_GetArrayItem(masks, i), (settings.masks[i] & 1023));
    if (settings.forceFrame >= blankCode(Format::V23)) cJSON_SetNumberValue(hold, -1);
    if (!encode(base.get(), out.v23Base)) return false;
    // V2.1/2.2 share the old handshake. Both accept fonts 0–10, mask bits 0–8,
    // and eight demos. Keep that projection valid while older panels are online.
    for (int i = 0; i < 6; ++i) cJSON_SetNumberValue(cJSON_GetArrayItem(masks, i), (settings.masks[i] & 511));
    if (settings.font > 10) cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(base.get(), "font"), 0);
    if (settings.forceFrame >= blankCode(Format::V21)) cJSON_SetNumberValue(hold, -1);
    return encode(base.get(), out.previousBase);
}

in_addr_t parseAddress(const String& ip) {
    struct in_addr address {};
    return inet_pton(AF_INET, ip.c_str(), &address) == 1 ? address.s_addr : 0;
}

void closeSocket() {
    if (udp >= 0) {
        close(udp);
        udp = -1;
    }
    triedBind = false;
    identity = 0;
    slave = SlaveState{};
    for (auto& peer : peers) peer = Peer{};
}

bool openSocket(uint32_t now) {
    if (udp >= 0) return true;
    if (triedBind && now - lastBind < 1500) return false;
    triedBind = true;
    lastBind = now;
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) return false;
    struct sockaddr_in local {};
    local.sin_family = AF_INET;
    local.sin_port = htons(PORT);
    local.sin_addr.s_addr = INADDR_ANY;
    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0 ||
        bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof(local)) < 0) {
        close(fd);
        return false;
    }
    udp = fd;
    identity = nonce();
    return true;
}

cJSON* message(const char* op) {
    cJSON* obj = cJSON_CreateObject();
    if (obj) {
        cJSON_AddNumberToObject(obj, "v", 2);
        cJSON_AddStringToObject(obj, "op", op);
    }
    return obj;
}

// Consumes obj, even when transmission fails. The next tick retries critical
// traffic until the receiver confirms that the complete snapshot was saved.
void sendMessage(in_addr_t address, cJSON* obj) {
    if (obj && address && cJSON_PrintPreallocated(obj, packet, sizeof(packet), false) &&
        strlen(packet) <= LAN_PAYLOAD) {
        struct sockaddr_in target {};
        target.sin_family = AF_INET;
        target.sin_port = htons(PORT);
        target.sin_addr.s_addr = address;
        sendto(udp, packet, strlen(packet), 0, reinterpret_cast<sockaddr*>(&target), sizeof(target));
    }
    cJSON_Delete(obj);
}

const cJSON* field(const cJSON* obj, const char* key) {
    return cJSON_GetObjectItemCaseSensitive(obj, key);
}

Format readFormat(const cJSON* obj) {
    if (!cJSON_IsTrue(field(obj, "sections"))) return Format::V20;
    if (!cJSON_IsTrue(field(obj, "show23"))) return Format::V21;
    return cJSON_IsTrue(field(obj, "show24")) ? Format::V24 : Format::V23;
}

bool number(const cJSON* obj, const char* key, uint32_t& out) {
    const cJSON* item = field(obj, key);
    if (!cJSON_IsNumber(item)) return false;
    const double d = item->valuedouble;
    if (!(d >= 0 && d <= UINT32_MAX) || floor(d) != d) return false;
    out = static_cast<uint32_t>(d);
    return true;
}

void sessionFields(cJSON* obj, uint32_t master, uint32_t client) {
    cJSON_AddNumberToObject(obj, "master", master);
    cJSON_AddNumberToObject(obj, "client", client);
}

void sendHello(uint32_t now) {
    slave.challenge = nonce();
    slave.helloSent = true;
    slave.helloAt = now;
    cJSON* obj = message("hello");
    cJSON_AddNumberToObject(obj, "client", identity);
    cJSON_AddNumberToObject(obj, "challenge", slave.challenge);
    cJSON_AddBoolToObject(obj, "sections", true);
    cJSON_AddBoolToObject(obj, "show23", true);
    cJSON_AddBoolToObject(obj, "show24", true);
    sendMessage(masterAddress, obj);
}

void sendAck() {
    cJSON* obj = message("ack");
    sessionFields(obj, slave.master, identity);
    cJSON_AddNumberToObject(obj, "revision", slave.acceptedRevision);
    sendMessage(masterAddress, obj);
}

void receiveMasterSide(int index, const char* op, const cJSON* obj, uint32_t now) {
    Peer& peer = peers[index];
    uint32_t client;
    if (!number(obj, "client", client) || !client) return;
    if (strcmp(op, "hello") == 0) {
        uint32_t challenge;
        if (!number(obj, "challenge", challenge) || !challenge) return;
        const Format format = readFormat(obj);
        if (client != peer.client || format != peer.format) {
            peer = Peer{};
            peer.client = client;
            peer.format = format;
        }
        peer.seen = now;
        cJSON* reply = message("welcome");
        sessionFields(reply, identity, client);
        cJSON_AddNumberToObject(reply, "challenge", challenge);
        cJSON_AddBoolToObject(reply, "sections", true);
        cJSON_AddBoolToObject(reply, "show23", format >= Format::V23);
        cJSON_AddBoolToObject(reply, "show24", format >= Format::V24);
        if (format >= Format::V23) cJSON_AddNumberToObject(reply, "masterMs", millis());
        sendMessage(peerAddresses[index], reply);
        return;
    }
    uint32_t master, acknowledged;
    if (strcmp(op, "ack") != 0 || client != peer.client ||
        !number(obj, "master", master) || master != identity ||
        !number(obj, "revision", acknowledged) || acknowledged != revision) return;
    if (peer.applied != acknowledged) peer.stateSent = false;
    peer.applied = acknowledged;
    peer.seen = now;
}

bool needsConfig(uint32_t rev) {
    if (slave.acceptedRevision == rev) {
        sendAck();  // The first ACK may have been lost.
        return false;
    }
    return !slave.acceptedRevision || newer(rev, slave.acceptedRevision);
}

void commitConfig(const cJSON* show, uint32_t rev, uint32_t slot, UnitSettings& cfg) {
    std::unique_ptr<UnitSettings> candidate(new (std::nothrow) UnitSettings(cfg));
    String error;
    if (!candidate || !showFromJson(show, candidate->assignedShow, error)) return;
    candidate->slot = slot;
    if (!saveSettings(*candidate, error)) return;
    // A font, location or ticker edit leaves the running scene's local time
    // origin valid. Keep its original expiry until a fresh state actually arrives.
    const auto& policy = candidate->assignedShow;
    const uint16_t mask = policy.masks[slot - 1];
    const bool held = policy.forceFrame >= 0 && (mask & (1u << policy.forceFrame));
    const bool eligible = slave.scene.kind == BlankFrame ? !(mask & 1u) : (mask & (1u << slave.scene.kind));
    if (cfg.slot != slot || !eligible || (held && slave.scene.kind != policy.forceFrame))
        slave.hasState = false;
    if (cfg.assignedShow.slaveNtp != policy.slaveNtp) slave.clockSet = false;
    cfg = std::move(*candidate);
    slave.acceptedRevision = rev;
    assignmentChanged = true;
    sendAck();
}

void receiveSection(cJSON* obj, uint32_t rev, UnitSettings& cfg) {
    uint32_t slot;
    const auto* name = field(obj, "section");
    if (!number(obj, "slot", slot) || slot < 2 || slot > 6 || !cJSON_IsString(name)) return;
    uint8_t index = 0;
    const uint8_t count = sectionCount(slave.format);
    while (index < count && strcmp(name->valuestring, SECTION_NAMES[index])) ++index;
    if (index == count || !needsConfig(rev)) return;

    auto& pending = slave.pending;
    if (pending.revision != rev) {
        if (pending.revision && !newer(rev, pending.revision)) return;
        pending = PendingConfig{};
        pending.revision = rev;
        pending.slot = slot;
    }
    if (pending.slot != slot || pending.section[index]) return;
    Json data(cJSON_DetachItemFromObjectCaseSensitive(obj, "data"));
    if (index == 1 || index == 2) {
        if (!cJSON_IsArray(data.get()) || cJSON_GetArraySize(data.get()) != 4) return;
    } else if (!cJSON_IsObject(data.get())) return;
    pending.section[index] = std::move(data);
    for (int i = 0; i < count; ++i) if (!pending.section[i]) return;

    // Detach the complete set before validating/committing it. A malformed
    // set or NVS failure will be recovered by the next complete retry.
    PendingConfig complete = std::move(pending);
    pending = PendingConfig{};
    auto& base = complete.section[0];
    auto& first = complete.section[1];
    auto& last = complete.section[2];
    while (last->child) {
        if (!add(first.get(), nullptr, Json(cJSON_DetachItemFromArray(last.get(), 0)))) return;
    }
    for (uint8_t i = 5; i < count; ++i)
        if (!add(first.get(), nullptr, std::move(complete.section[i]))) return;
    if (!add(base.get(), "demos", std::move(first))) return;
    for (const char* key : {"marketTickers", "cryptoTickers"}) {
        Json rows(cJSON_DetachItemFromObjectCaseSensitive(complete.section[3].get(), key));
        if (!cJSON_IsArray(rows.get()) || cJSON_GetArraySize(rows.get()) != TickerCount) return;
        if (slave.format >= Format::V23) {
            cJSON* labels = cJSON_GetObjectItemCaseSensitive(complete.section[4].get(), key);
            if (!cJSON_IsArray(labels) || cJSON_GetArraySize(labels) != TickerCount) return;
            for (auto* row = rows->child; row; row = row->next) {
                Json label(cJSON_DetachItemFromArray(labels, 0));
                if (!cJSON_IsObject(row) || !cJSON_IsString(label.get()) || !add(row, "displayName", std::move(label))) return;
            }
        }
        if (!add(base.get(), key, std::move(rows))) return;
    }
    commitConfig(base.get(), rev, slot, cfg);
}

int64_t unixMs() {
    struct timeval tv {};
    gettimeofday(&tv, nullptr);
    return static_cast<int64_t>(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
}

void disciplineClock(const cJSON* obj, uint32_t now) {
    if (slave.clockSet && now - slave.clockSetAt < 5000) return;
    const cJSON* stamp = field(obj, "utcMs");
    if (!cJSON_IsNumber(stamp) || !(stamp->valuedouble >= EARLIEST_MS &&
        stamp->valuedouble < LATEST_MS)) return;
    const int64_t target = static_cast<int64_t>(stamp->valuedouble) + slave.pathMs;
    const int64_t difference = target - unixMs();
    if (difference < -20 || difference > 20) {
        timeval tv {};
        tv.tv_sec = target / 1000;
        tv.tv_usec = (target % 1000) * 1000;
        settimeofday(&tv, nullptr);
    }
    slave.clockSet = true;
    slave.clockSetAt = now;
}

void receiveState(const cJSON* obj, uint32_t rev, const UnitSettings& cfg, uint32_t now) {
    uint32_t seq, slot, kind, age, stamp, seed;
    const uint8_t wireBlank = blankCode(slave.format);
    if (rev != slave.acceptedRevision || !number(obj, "seq", seq) || !seq ||
        (slave.hasState && !newer(seq, slave.lastSequence)) ||
        !number(obj, "slot", slot) || slot != cfg.slot ||
        !number(obj, "kind", kind) || kind > wireBlank ||
        !number(obj, "ageMs", age) || !number(obj, "start", stamp) ||
        !number(obj, "seed", seed)) return;
    if (kind == wireBlank) kind = BlankFrame;
    uint32_t duration = 0;
    const bool group = usesGroupCue(kind);
    if (group && (!number(obj, "durationMs", duration) || duration > 86400000UL)) return;
    const bool newScene = !slave.hasState || slave.scene.kind != kind ||
                          slave.scene.seed != seed || slave.sceneStamp != stamp;
    if (newScene || (group && slave.calibrated)) {
        slave.scene.kind = kind;
        uint32_t start = now - age;
        if (group && slave.calibrated) {
            start = stamp + slave.masterToLocal;
            // The midpoint approximation can place a just-started event a few
            // milliseconds ahead of now. Its elapsed counter must begin at zero.
            if (age < 100 && int32_t(start - now) > 0) start = now;
        }
        slave.scene.startedMs = start;
        slave.scene.seed = seed;
        slave.sceneStamp = stamp;
    }
    slave.scene.durationMs = duration;
    slave.lastSequence = seq;
    slave.hasState = true;
    slave.stateAt = now;
    if (!cfg.assignedShow.slaveNtp) disciplineClock(obj, now);
}

void receiveSlaveSide(const char* op, cJSON* obj, UnitSettings& cfg, uint32_t now) {
    uint32_t master, client;
    if (!number(obj, "client", client) || client != identity ||
        !number(obj, "master", master) || !master) return;
    if (strcmp(op, "welcome") == 0) {
        uint32_t challenge;
        if (!slave.challenge || !number(obj, "challenge", challenge) ||
            challenge != slave.challenge) return;
        slave.challenge = 0;
        // Half the latest LAN round trip estimates the one-way delay.
        // Ignore long pauses caused by reconnects or a busy application loop.
        const uint32_t halfRtt = (now - slave.helloAt) / 2;
        if (halfRtt <= 40) slave.pathMs = halfRtt;
        const Format format = readFormat(obj);
        if (master != slave.master || format != slave.format) {
            slave.pending = PendingConfig{};
            slave.acceptedRevision = 0;
            slave.hasState = false;
            slave.clockSet = false;
            slave.calibrated = false;
            slave.master = master;
        }
        slave.format = format;
        uint32_t masterMs;
        const uint32_t rtt = now - slave.helloAt;
        if (format >= Format::V23 && rtt <= 80 && number(obj, "masterMs", masterMs) &&
            (!slave.calibrated || rtt <= slave.bestRtt || now - slave.calibratedAt > 30000)) {
            slave.calibrated = true;
            slave.masterToLocal = now - rtt / 2 - masterMs;
            slave.bestRtt = rtt;
            slave.calibratedAt = now;
        }
        slave.seen = now;
        return;
    }
    uint32_t rev;
    if (master != slave.master || !number(obj, "revision", rev) || !rev) return;
    if (slave.format != Format::V20 && strcmp(op, "configPart") == 0) {
        receiveSection(obj, rev, cfg);
    } else if (slave.format == Format::V20 && strcmp(op, "config") == 0) {
        uint32_t slot;
        if (number(obj, "slot", slot) && slot >= 2 && slot <= 6 && needsConfig(rev))
            commitConfig(field(obj, "show"), rev, slot, cfg);
    } else if (strcmp(op, "state") == 0) {
        receiveState(obj, rev, cfg, now);
    } else {
        return;
    }
    slave.seen = now;
}

void receivePackets(UnitSettings& cfg, uint32_t now) {
    // Bound network processing to leave time for display, HTTP and OTA work.
    for (int i = 0; i < 12; ++i) {
        sockaddr_in source {};
        socklen_t len = sizeof(source);
        int bytes = recvfrom(udp, packet, sizeof(packet), 0,
                             reinterpret_cast<sockaddr*>(&source), &len);
        if (bytes < 0) break;
        if (!bytes || bytes > static_cast<int>(PACKET_LIMIT) || source.sin_port != htons(PORT)) continue;
        const in_addr_t ip = source.sin_addr.s_addr;
        int index = -1;
        if (role == Role::Master) {
            for (int p = 0; p < 5; ++p) if (peerAddresses[p] == ip && ip) { index = p; break; }
            if (index < 0) continue;
        } else if (!masterAddress || ip != masterAddress) {
            continue;
        }
        // cJSON owns the parsed field strings, so replies may reuse packet.
        String parseError;
        cJSON* obj = parseBoundedJson(packet, bytes, parseError);
        uint32_t version;
        const cJSON* op = field(obj, "op");
        if (obj && number(obj, "v", version) && version == 2 &&
            cJSON_IsString(op)) {
            if (role == Role::Master) receiveMasterSide(index, op->valuestring, obj, now);
            else receiveSlaveSide(op->valuestring, obj, cfg, now);
        }
        cJSON_Delete(obj);
    }
}

void sendSnapshots(const Scene scenes[6], uint32_t now) {
    if (!cached.legacy.length() || !scenes) return;
    for (int i = 0; i < 5; ++i) {
        Peer& peer = peers[i];
        if (!peer.client) continue;
        if (now - peer.seen > EXPIRE_MS) {
            peer = Peer{};
            continue;
        }
        const uint32_t gap = peer.nextSection ? SECTION_GAP_MS : RETRY_MS;
        if (peer.applied != revision && (!peer.configSent || now - peer.configAt >= gap)) {
            const uint8_t count = sectionCount(peer.format);
            cJSON* obj = message(count ? "configPart" : "config");
            sessionFields(obj, identity, peer.client);
            cJSON_AddNumberToObject(obj, "slot", i + 2);
            cJSON_AddNumberToObject(obj, "revision", revision);
            if (count) {
                cJSON_AddStringToObject(obj, "section", SECTION_NAMES[peer.nextSection]);
                const String& data = peer.nextSection || peer.format == Format::V24 ? cached.section[peer.nextSection]
                                     : peer.format == Format::V23 ? cached.v23Base : cached.previousBase;
                cJSON_AddRawToObject(obj, "data", data.c_str());
                peer.nextSection = (peer.nextSection + 1) % count;
            } else {
                cJSON_AddRawToObject(obj, "show", cached.legacy.c_str());
            }
            sendMessage(peerAddresses[i], obj);
            peer.configSent = true;
            peer.configAt = now;
        }
        const Scene& scene = scenes[i + 1];
        const uint32_t stateGap = usesGroupCue(scene.kind) && now - scene.startedMs < GroupCueLeadMs
                                ? 60 : HEARTBEAT_MS;
        if (peer.stateSent && sameScene(scene, peer.lastScene) && now - peer.stateAt < stateGap) continue;
        cJSON* obj = message("state");
        sessionFields(obj, identity, peer.client);
        cJSON_AddNumberToObject(obj, "slot", i + 2);
        cJSON_AddNumberToObject(obj, "revision", revision);
        stateSequence = next(stateSequence);
        cJSON_AddNumberToObject(obj, "seq", stateSequence);
        const uint8_t wireBlank = blankCode(peer.format);
        uint8_t kind = scene.kind;
        if (kind == BlankFrame) kind = wireBlank;
        else if (kind >= wireBlank) kind = cached.clockEnabled[i+1] ? 0 : wireBlank;
        cJSON_AddNumberToObject(obj, "kind", kind);
        cJSON_AddNumberToObject(obj, "ageMs", now - scene.startedMs);
        cJSON_AddNumberToObject(obj, "start", scene.startedMs);
        cJSON_AddNumberToObject(obj, "seed", scene.seed);
        if (kind < wireBlank && usesGroupCue(kind)) cJSON_AddNumberToObject(obj, "durationMs", scene.durationMs);
        const int64_t utc = unixMs();
        if (utc >= EARLIEST_MS && utc < LATEST_MS) cJSON_AddNumberToObject(obj, "utcMs", static_cast<double>(utc));
        sendMessage(peerAddresses[i], obj);
        peer.lastScene = scene;
        peer.stateSent = true;
        peer.stateAt = now;
    }
}

}  // namespace

void configure(const UnitSettings& cfg) {
    in_addr_t master = parseAddress(cfg.masterIp);
    in_addr_t targets[5];
    for (int i = 0; i < 5; ++i) targets[i] = parseAddress(cfg.slaveIps[i]);
    if (role != cfg.role || master != masterAddress ||
        memcmp(targets, peerAddresses, sizeof(targets)) != 0) closeSocket();
    role = cfg.role;
    masterAddress = master;
    memcpy(peerAddresses, targets, sizeof(targets));
    if (role != Role::Master) {
        cached = Snapshot{};
        snapshotPending = false;
        return;
    }
    Snapshot updated;
    snapshotAttempt = millis();
    snapshotPending = !buildSnapshot(cfg.show, updated);
    if (snapshotPending) return;
    bool changed = false;
    for (uint8_t i = 0; i < SECTION_COUNT; ++i) {
        if (updated.section[i] != cached.section[i]) changed = true;
    }
    if (changed) {
        cached = std::move(updated);
        revision = next(revision);
        for (auto& peer : peers) {
            peer.configSent = false;
            peer.stateSent = false;
            peer.nextSection = 0;
        }
    }
}

void tick(bool lanUp, UnitSettings& cfg, const Scene scenes[6]) {
    if (!lanUp || role == Role::Standalone) {
        if (udp >= 0 || triedBind) closeSocket();
        return;
    }
    const uint32_t now = millis();
    if (!openSocket(now)) return;
    if (role == Role::Slave && slave.master && now - slave.seen > EXPIRE_MS) {
        // A fresh client token also rejects old delayed traffic after recovery.
        slave = SlaveState{};
        identity = nonce();
    }
    receivePackets(cfg, now);
    if (role == Role::Master) {
        if (snapshotPending && now - snapshotAttempt >= RETRY_MS) configure(cfg);
        if (!snapshotPending) sendSnapshots(scenes, now);
    }
    else if (masterAddress && (!slave.helloSent || now - slave.helloAt >= HELLO_MS)) sendHello(now);
}

bool slaveScene(Scene& out) {
    if (!masterOnline() || !slave.hasState || millis() - slave.stateAt > EXPIRE_MS) return false;
    if (usesGroupCue(slave.scene.kind) && slave.scene.durationMs &&
        millis() - slave.scene.startedMs >= GroupCueLeadMs + slave.scene.durationMs)
        return false;
    out = slave.scene;
    return true;
}

bool masterOnline() {
    return role == Role::Slave && udp >= 0 && slave.master && millis() - slave.seen <= EXPIRE_MS;
}

bool peerOnline(uint8_t slot) {
    if (role != Role::Master || udp < 0 || slot < 2 || slot > 6) return false;
    const Peer& peer = peers[slot - 2];
    return peer.client && millis() - peer.seen <= EXPIRE_MS;
}

bool peerSynced(uint8_t slot) {
    return !snapshotPending && peerOnline(slot) && peers[slot - 2].applied == revision;
}

bool consumeAssignmentChange() {
    bool changed = assignmentChanged;
    assignmentChanged = false;
    return changed;
}

}  // namespace cluster
