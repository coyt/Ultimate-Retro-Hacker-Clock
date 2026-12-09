#include "cluster.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>

#ifdef NDEBUG
#error This suite requires assertions.
#endif

using cluster::Scene;
using std::string;

struct Datagram {
    int from, to;
    uint16_t port;
    string json;
    int64_t deliverAt = 0;
    bool is(const char* op) const {
        return json.find(string("\"op\":\"") + op + "\"") != string::npos;
    }
};

struct Device {
    UnitSettings cfg;
    std::deque<Datagram> inbox;
    string flash, legacyFlash, pending;
    size_t freePageBudget = SIZE_MAX;
    bool erasingLegacy = false;
    int64_t epoch = 0;
    bool paused = false, lan = true, failCommit = false;
    unsigned writes = 0, clockSteps = 0;
};

Device devices[6];
Scene scenes[6];
std::deque<Datagram> history;
uint32_t now = UINT32_MAX - 4000;
int64_t elapsed = 0;
int active = 0;
bool dropConfig = false, dropAck = false;
bool dropPanel3State = false;
bool legacyPanel6 = false;
bool previousPanel5 = false;
bool v23Panel4 = false;
bool dropNextDharma = false;
bool dropNextWopr = false;
bool varyingClocks = false;
size_t maxPacket = 0;

int nvs_open(const char*, nvs_open_mode_t mode, nvs_handle_t* handle) {
    if (mode == NVS_READONLY && devices[active].flash.empty() && devices[active].legacyFlash.empty()) return ESP_ERR_NVS_NOT_FOUND;
    *handle = 1;
    return ESP_OK;
}
int readFlash(const string& flash, void* dest, size_t* size) {
    if (flash.empty()) return ESP_ERR_NVS_NOT_FOUND;
    if (dest) {
        assert(*size >= flash.size() + 1);
        std::memcpy(dest, flash.c_str(), flash.size() + 1);
    }
    *size = flash.size() + 1;
    return ESP_OK;
}
int nvs_get_str(nvs_handle_t, const char* key, char* dest, size_t* size) {
    assert(std::strcmp(key, "config") == 0);
    return readFlash(devices[active].legacyFlash, dest, size);
}
int nvs_get_blob(nvs_handle_t, const char* key, void* dest, size_t* size) {
    assert(std::strcmp(key, "config2") == 0);
    return readFlash(devices[active].flash, dest, size);
}
int nvs_set_blob(nvs_handle_t, const char* key, const void* value, size_t size) {
    assert(std::strcmp(key, "config2") == 0);
    const auto* text = static_cast<const char*>(value);
    assert(size == strlen(text) + 1);
    // Account for the active entries plus a new generation before reclaim.
    // ESP-IDF has 126 32-byte entries/page and keeps one empty GC page.
    auto blobEntries = [](size_t bytes) -> size_t {
        return bytes ? (bytes+31)/32 + (bytes+3999)/4000 + 2 : 0;
    };
    const auto& d = devices[active];
    size_t oldStringEntries = d.legacyFlash.empty() ? 0 : 1 + (d.legacyFlash.size()+32)/32;
    if (oldStringEntries + blobEntries(d.flash.size()) + blobEntries(size) > d.freePageBudget)
        return ESP_ERR_NVS_NOT_ENOUGH_SPACE;
    devices[active].pending = text;
    return ESP_OK;
}
int nvs_erase_key(nvs_handle_t, const char* key) {
    assert(!strcmp(key, "config"));
    if (devices[active].legacyFlash.empty()) return ESP_ERR_NVS_NOT_FOUND;
    devices[active].erasingLegacy = true;
    return ESP_OK;
}
int nvs_commit(nvs_handle_t) {
    auto& device = devices[active];
    if (device.failCommit) return ESP_ERR_NO_MEM;
    if (device.erasingLegacy) {
        device.legacyFlash.clear();
        device.erasingLegacy = false;
    }
    else device.flash = device.pending;
    ++device.writes;
    return ESP_OK;
}
void nvs_close(nvs_handle_t) {
    devices[active].pending.clear();
    devices[active].erasingLegacy = false;
}

void settingsUpgrade() {
    const char* legacy = R"({"schema":1,"role":"slave","slot":4,"masterIp":"10.0.0.1","slaveIps":["","","","",""],"ssid":"art","password":"private-password","otaPassword":"shared-ota"})";
    cJSON* root = cJSON_Parse(legacy);
    assert(root);
    ShowSettings saved;
    saved.masks[3] = 9;  // Clock and the old combined ticker.
    saved.demos[2].intervalSec = 147;
    saved.font = 7;
    saved.galleryUrl = "https://immanencepure.xyz";
    cJSON* oldShow = showToJson(saved);
    assert(oldShow);
    for (const char* field : {"hour12", "forceFrame", "marketTickers", "cryptoTickers", "weatherLocation"})
        cJSON_DeleteItemFromObject(oldShow, field);
    auto* demos = cJSON_GetObjectItem(oldShow, "demos");
    while (cJSON_GetArraySize(demos) > 5) cJSON_DeleteItemFromArray(demos, 5);
    cJSON_AddItemToObject(root, "show", oldShow);
    cJSON_AddItemToObject(root, "assignedShow", cJSON_Duplicate(oldShow, true));
    char* printed = cJSON_PrintUnformatted(root);
    devices[0].legacyFlash = printed;
    cJSON_free(printed);
    cJSON_Delete(root);

    UnitSettings unit;
    String error;
    assert(loadSettings(unit, error));
    assert(unit.slot == 4 && unit.role == Role::Slave && unit.masterIp == "10.0.0.1");
    assert(unit.ssid == "art" && unit.password == "private-password" && unit.otaPassword == "shared-ota");
    for (const auto* show : {&unit.show, &unit.assignedShow}) {
        assert(show->font == 7 && !show->hour12 && show->forceFrame == -1 && show->galleryUrl.empty());
        assert(show->masks[3] == 73 && show->masks[2] == 1 && show->demos[5].intervalSec == 147);
        assert(show->weatherLocation == "Riverview, Florida, USA" && show->marketTickers[0].enabled);
    }
    assert(devices[0].writes == 0);
    unit.assignedShow.forceFrame = 8;
    unit.assignedShow.masks[3] |= 256;
    unit.assignedShow.hour12 = true;
    unit.assignedShow.font = 11;
    assert(saveSettings(unit, error));
    assert(configJson(unit).size() * 2 > 4000);  // Two verbose snapshots exceed the NVS string cap.
    assert(devices[0].flash.size() < 4000 && devices[0].flash.find("[[\"symbol\",\"enabled\",\"displayName\"],") != string::npos);
    assert(saveSettings(unit, error) && devices[0].writes == 1);
    devices[0].failCommit = true;
    unit.assignedShow.font = 8;
    assert(!saveSettings(unit, error));
    assert(loadSettings(unit, error) && unit.assignedShow.font == 11);
    assert(unit.assignedShow.forceFrame == 8 && unit.assignedShow.masks[3] == 329 && unit.assignedShow.hour12);
    assert(unit.ssid == "art" && unit.otaPassword == "shared-ota");
    devices[0].failCommit = false;

    // A running 2.1/2.2 slave stores two schema-2 compact tables. Recreate
    // that disk layout from the matching columns instead of testing UI JSON.
    auto* v22 = cJSON_Parse(devices[0].flash.c_str());
    cJSON_SetNumberValue(cJSON_GetObjectItem(v22, "schema"), 2);
    for (const char* field : {"show", "assignedShow"}) {
        auto* program = cJSON_GetObjectItem(v22, field);
        auto* timings = cJSON_GetObjectItem(program, "demos");
        assert(cJSON_GetArraySize(timings) == DemoCount+1);
        while (cJSON_GetArraySize(timings) > 9) cJSON_DeleteItemFromArray(timings, 9);
        for (const char* list : {"marketTickers", "cryptoTickers"}) {
            auto* rows = cJSON_GetObjectItem(program, list);
            for (auto* row=rows->child; row; row=row->next) cJSON_DeleteItemFromArray(row, 2);
        }
    }
    printed = cJSON_PrintUnformatted(v22);
    devices[0].flash = printed;
    cJSON_free(printed);
    cJSON_Delete(v22);
    unsigned beforeUpgrade = devices[0].writes;
    assert(loadSettings(unit, error) && devices[0].writes == beforeUpgrade);
    assert(unit.slot == 4 && unit.show.masks[3] == 73 && unit.assignedShow.masks[3] == 329);
    assert(unit.assignedShow.forceFrame == 8 && unit.assignedShow.font == 11 && unit.show.demos[2].intervalSec == 147);
    assert(!unit.show.marketTickers[0].displayName[0] && !unit.assignedShow.cryptoTickers[0].displayName[0]);
    assert(unit.ssid == "art" && unit.show.demos[DharmaFrame-1].intervalSec == DemoTiming{}.intervalSec);

    // A 2.3 panel may have a DHARMA hold, custom timings and named tickers in
    // both stored programs. The 2.4 scene starts unchecked after migration.
    unit.assignedShow.forceFrame = DharmaFrame;
    unit.assignedShow.masks[3] |= 1u << DharmaFrame;
    unit.show.demos[DharmaFrame-1].intervalSec = 815;
    strcpy(unit.assignedShow.marketTickers[0].displayName, "Gold futures");
    assert(saveSettings(unit, error));
    auto* v23 = cJSON_Parse(devices[0].flash.c_str());
    cJSON_SetNumberValue(cJSON_GetObjectItem(v23, "schema"), 3);
    for (const char* field : {"show", "assignedShow"}) {
        auto* timings = cJSON_GetObjectItem(cJSON_GetObjectItem(v23, field), "demos");
        cJSON_DeleteItemFromArray(timings, WoprCommandFrame);  // First row is the header.
    }
    printed = cJSON_PrintUnformatted(v23);
    devices[0].flash = printed;
    cJSON_free(printed);
    cJSON_Delete(v23);
    beforeUpgrade = devices[0].writes;
    assert(loadSettings(unit, error) && devices[0].writes == beforeUpgrade);
    assert(unit.role == Role::Slave && unit.slot == 4 && unit.otaPassword == "shared-ota");
    assert(unit.assignedShow.forceFrame == DharmaFrame && unit.assignedShow.masks[3] == 841);
    assert(unit.show.demos[DharmaFrame-1].intervalSec == 815 && !strcmp(unit.assignedShow.marketTickers[0].displayName, "Gold futures"));
    for (auto* show : {&unit.show, &unit.assignedShow}) {
        for (auto mask : show->masks) assert(!(mask & (1u << WoprCommandFrame)));
        assert(show->demos[WoprCommandFrame-1].intervalSec == DemoTiming{}.intervalSec);
    }

    // Worst JSON escaping in both shows and credentials, and realistic space
    // for system settings (32 entries) and the flash GC page (126 entries).
    devices[0].freePageBudget = 4*126 - 32;
    unit.ssid = string(32, '\x01');
    unit.password = string(63, '\x01');
    unit.otaPassword = string(64, '\x01');
    unit.masterIp = "192.168.100.199";
    for (int i=0; i<5; ++i) unit.slaveIps[i] = "192.168.100." + std::to_string(100+i);
    for (auto* show : {&unit.show, &unit.assignedShow}) {
        show->forceFrame = WoprCommandFrame;
        for (auto& mask : show->masks) mask = (1U<<FrameCount)-1;
        show->weatherLocation = string(80, '"');
        show->timezone = string(95, 'A') + "0";
        show->galleryUrl = "https://" + string(63, 'a') + "." + string(24, 'b');
        for (auto* tickers : {show->marketTickers, show->cryptoTickers})
            for (int i=0; i<TickerCount; ++i) {
                strcpy(tickers[i].symbol, "ABCDEFGHIJKLMNOP");
                strcpy(tickers[i].displayName, string(TickerDisplayNameMax, '"').c_str());
                tickers[i].enabled = true;
            }
        for (auto& demo : show->demos) {
            demo.randomInterval = demo.randomDuration = false;
            demo.intervalSec = demo.intervalMinSec = demo.intervalMaxSec = 604800;
            demo.durationSec = demo.durationMinSec = demo.durationMaxSec = 86400;
        }
    }
    assert(saveSettings(unit, error) && devices[0].flash.size() < 7000);
    assert(loadSettings(unit, error));
    for (int edit=0; edit<3; ++edit) {
        unit.assignedShow.cryptoTickers[9].displayName[0] = 'A'+edit;
        assert(saveSettings(unit, error) && loadSettings(unit, error));
        assert(unit.assignedShow.cryptoTickers[9].displayName[0] == 'A'+edit);
    }
    assert(devices[0].legacyFlash.empty() && unit.slot == 4 && unit.assignedShow.forceFrame == WoprCommandFrame);
    assert(unit.assignedShow.masks[5] == 2047 && unit.show.demos[WoprCommandFrame-1].durationSec == 86400);
    assert(unit.ssid == string(32, '\x01') && unit.password == string(63, '\x01') && unit.otaPassword == string(64, '\x01'));
    assert(!strcmp(unit.assignedShow.cryptoTickers[9].symbol, "ABCDEFGHIJKLMNOP"));
    assert(unit.show.weatherLocation == string(80, '"') && unit.assignedShow.demos[7].durationSec == 86400);

    auto* edit = cJSON_CreateObject();
    auto* show = showToJson(unit.show);
    assert(cJSON_AddItemToObject(edit, "show", show));
    auto* ticker = cJSON_GetArrayItem(cJSON_GetObjectItem(show, "marketTickers"), 0);
    auto* symbol = cJSON_GetObjectItem(ticker, "symbol");
    auto* name = cJSON_GetObjectItem(ticker, "displayName");
    auto* forced = cJSON_GetObjectItem(show, "forceFrame");
    auto apply = [&]() {
        char* text = cJSON_PrintUnformatted(edit);
        bool result = applyConfigJson(text, unit, error);
        cJSON_free(text);
        return result;
    };
    cJSON_SetValuestring(symbol, "brk-b");
    cJSON_SetValuestring(name, "Berkshire, Class B");
    cJSON_SetNumberValue(forced, 8);
    assert(apply() && !strcmp(unit.show.marketTickers[0].symbol, "BRK-B") && unit.show.forceFrame == 8);
    assert(!strcmp(unit.show.marketTickers[0].displayName, "Berkshire, Class B"));
    for (const string& invalid : {string(TickerDisplayNameMax+1,'A'), string("line\nbreak"), string("Euro\xc3\xa9")}) {
        cJSON_SetValuestring(name, invalid.c_str());
        assert(!apply() && !strcmp(unit.show.marketTickers[0].displayName, "Berkshire, Class B"));
    }
    cJSON_SetValuestring(name, "");
    cJSON_SetValuestring(symbol, "");  // An enabled empty row is invalid.
    assert(!apply() && !strcmp(unit.show.marketTickers[0].symbol, "BRK-B"));
    cJSON_SetValuestring(symbol, "ABC");
    cJSON_SetNumberValue(forced, BlankFrame);   // Blank is not an eligible forced frame.
    assert(!apply() && unit.show.forceFrame == 8 && !strcmp(unit.show.marketTickers[0].symbol, "BRK-B"));
    cJSON_Delete(edit);
    devices[0] = Device{};
}

namespace hardware {
// Constants are private to this in-memory network. It has six routable addresses.
using in_addr_t = uint32_t;
struct in_addr { in_addr_t s_addr; };
struct sockaddr {};
struct sockaddr_in { int sin_family; uint16_t sin_port; in_addr sin_addr; };
using socklen_t = unsigned;
enum {AF_INET=2, SOCK_DGRAM=2, IPPROTO_UDP=17, INADDR_ANY=0, F_SETFL=1, O_NONBLOCK=1};
uint16_t htons(uint16_t x) { return uint16_t(x << 8 | x >> 8); }
int inet_pton(int, const char* text, in_addr* addr) {
    unsigned a,b,c,d;
    if (std::sscanf(text,"%u.%u.%u.%u",&a,&b,&c,&d) != 4) return 0;
    addr->s_addr = d;
    return 1;
}
int socket(int,int,int) { return active; }
int fcntl(int,int,int) { return 0; }
int bind(int,sockaddr*,size_t) { return 0; }
int close(int fd) { devices[fd].inbox.clear(); return 0; }
int sendto(int fd, const char* data, size_t size, int, sockaddr* addr, size_t) {
    auto* dst = reinterpret_cast<sockaddr_in*>(addr);
    Datagram msg{fd, int(dst->sin_addr.s_addr)-1, dst->sin_port, string(data,size)};
    const int node = fd ? fd : msg.to;
    if (varyingClocks) msg.deliverAt = elapsed + 10 * ((node - 1) % 3 + 1) + (fd == 0 ? 10 : 0);
    if (legacyPanel6 && ((fd == 5 && msg.is("hello")) || (msg.to == 5 && msg.is("welcome")))) {
        // The 2.0 hello and welcome omit the capability flag.
        auto pos = msg.json.find(",\"sections\":true");
        assert(pos != string::npos);
        msg.json.erase(pos, strlen(",\"sections\":true"));
    }
    if (previousPanel5 && node == 4 && (msg.is("hello") || msg.is("welcome"))) {
        const auto pos = msg.json.find(",\"show23\":");
        assert(pos != string::npos);
        msg.json.erase(pos, msg.json.size()-pos-1);
    }
    if (v23Panel4 && node == 3 && (msg.is("hello") || msg.is("welcome"))) {
        const auto pos = msg.json.find(",\"show24\":");
        assert(pos != string::npos);
        const auto end = msg.json.find_first_of(",}", pos + 1);
        msg.json.erase(pos, end - pos);  // Retain the 2.3 master's timing sample.
    }
    assert(msg.to >= 0 && msg.to < 6);
    assert(msg.json.find("private-password") == string::npos);
    maxPacket = std::max(maxPacket,size);
    history.push_back(msg);
    if (dropConfig && msg.to == 1 && msg.is("configPart")) dropConfig = false;
    else if (dropNextDharma && msg.to == 1 && msg.is("state") && msg.json.find("\"kind\":9") != string::npos) dropNextDharma = false;
    else if (dropNextWopr && msg.to == 1 && msg.is("state") && msg.json.find("\"kind\":10") != string::npos) dropNextWopr = false;
    else if (dropAck && fd == 2 && msg.is("ack")) dropAck = false;
    else if (dropPanel3State && msg.to == 2 && msg.is("state")) return int(size);
    else if (devices[msg.to].lan && !devices[msg.to].paused)
        devices[msg.to].inbox.push_back(msg);
    return int(size);
}
int recvfrom(int fd, char* data, size_t limit, int, sockaddr* addr, socklen_t*) {
    auto& inbox = devices[fd].inbox;
    if (inbox.empty()) return -1;
    const auto& msg = inbox.front();
    if (msg.deliverAt > elapsed) return -1;
    auto* src = reinterpret_cast<sockaddr_in*>(addr);
    src->sin_port = msg.port;
    src->sin_addr.s_addr = msg.from+1;
    const size_t n = std::min(limit,msg.json.size());
    std::memcpy(data,msg.json.data(),n);
    inbox.pop_front();
    return int(n);
}

struct timeval { int64_t tv_sec, tv_usec; };
int gettimeofday(timeval* t, void*) {
    auto ms = devices[active].epoch + elapsed;
    t->tv_sec = ms/1000;
    t->tv_usec = ms%1000*1000;
    return 0;
}
int settimeofday(const timeval* t, void*) {
    devices[active].epoch = t->tv_sec*1000 + t->tv_usec/1000 - elapsed;
    ++devices[active].clockSteps;
    return 0;
}
uint32_t millis() { return now + (varyingClocks && active < 6 ? uint32_t(active) * 17000000U : 0); }
uint32_t esp_random() {
    static uint32_t state = 123456789u;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}
}  // namespace hardware

struct PanelApi {
    void (*configure)(const UnitSettings&);
    void (*tick)(bool,UnitSettings&,const Scene*);
    bool (*scene)(Scene&);
    bool (*master)();
    bool (*peer)(uint8_t);
    bool (*synced)(uint8_t);
};
#include "panels.inc"

void configure(int i) {
    active = i;
    api[i].configure(devices[i].cfg);
}
void advance(unsigned ms) {
    for (unsigned step=0; step<ms; step+=10) {
        for (active=0; active<6; ++active) {
            auto& d = devices[active];
            if (!d.paused) api[active].tick(d.lan,d.cfg,scenes);
        }
        now += 10;
        elapsed += 10;
    }
}
void expectSynchronized(int font) {
    for (int i=1; i<6; ++i) {
        active = 0;
        assert(api[0].synced(i+1));
        active = i;
        const auto& cfg = devices[i].cfg;
        assert(api[i].master() && cfg.slot == i+1 && cfg.assignedShow.font == font);
        Scene s;
        assert(api[i].scene(s) && s.kind == scenes[i].kind && s.seed == scenes[i].seed);
    }
}
Datagram previous(const char* op, int to, const char* section = "") {
    for (auto p=history.rbegin(); p!=history.rend(); ++p)
        if (p->to == to && p->is(op) && p->json.find(section) != string::npos) return *p;
    std::abort();
}

int main() {
    settingsUpgrade();
    devices[0].epoch = 1780000000000LL;
    for (int i=0; i<6; ++i) {
        auto& cfg = devices[i].cfg;
        cfg.role = i ? Role::Slave : Role::Master;
        cfg.ssid = "home";
        cfg.password = "private-password";
        if (i) cfg.masterIp = "10.0.0.1";
        else for (int j=0; j<5; ++j) cfg.slaveIps[j] = "10.0.0." + std::to_string(j+2);
        scenes[i] = {uint8_t(i), now, uint32_t(i*1025)};
        configure(i);
    }

    dropConfig = dropAck = devices[3].failCommit = true;
    advance(600);
    assert(devices[1].cfg.slot == 0 && devices[3].cfg.slot == 0);
    assert(!api[0].synced(4));
    advance(1200);
    devices[3].failCommit = false;
    advance(1200);
    expectSynchronized(0);
    for (int i=1; i<6; ++i) assert(devices[i].writes == 1 && devices[i].clockSteps == 1);

    auto oldConfig = previous("configPart",1);
    auto oldState = previous("state",1);
    auto& show = devices[0].cfg.show;
    show.font = 6;
    show.slaveNtp = true;
    configure(0);
    scenes[1] = {5, now, 123456};
    devices[1].epoch = 123;
    advance(180);
    expectSynchronized(6);
    assert(devices[1].epoch == 123 && devices[1].clockSteps == 1);
    devices[1].inbox.push_back(oldConfig);
    devices[1].inbox.push_back(oldState);
    advance(20);
    expectSynchronized(6);

    auto state = previous("state",1);
    scenes[1] = {4, now, 42};
    advance(80);
    devices[1].inbox.push_back(state);
    advance(10);
    expectSynchronized(6);
    devices[2].paused = true;
    advance(6200);
    assert(!api[0].peer(3));
    devices[2].paused = false;
    advance(2500);
    expectSynchronized(6);
    assert(devices[2].writes == 2 && now < 10000);  // millis() wrapped during the run.

    auto staleWelcome = previous("welcome",1);
    auto staleConfig = previous("configPart",1);
    devices[0].lan = false;
    advance(6000);
    Scene s;
    assert(!api[1].master() && !api[1].scene(s));
    assert(devices[1].cfg.slot == 2 && devices[1].cfg.assignedShow.font == 6);
    devices[0].lan = true;
    show.font = 4;
    configure(0);
    advance(2500);
    expectSynchronized(4);
    devices[1].inbox.push_back(staleWelcome);
    devices[1].inbox.push_back(staleConfig);
    advance(10);
    expectSynchronized(4);

    devices[1].cfg.role = Role::Standalone;
    configure(1);
    advance(6000);
    assert(!api[1].master() && !api[0].peer(2));
    devices[1].cfg.role = Role::Slave;
    devices[1].cfg.masterIp = "10.0.0.6";
    configure(1);
    devices[1].inbox.push_back(staleConfig);
    advance(2000);
    assert(!api[1].master());
    devices[1].cfg.masterIp = "10.0.0.1";
    configure(1);
    advance(2500);
    expectSynchronized(4);

    show.timezone = string(95,'A') + "0";
    show.galleryUrl = "https://" + string(63,'a') + "." + string(24,'b');
    show.minDurationSec = show.maxDurationSec = 86400;
    for (auto& demo : show.demos) {
        demo.intervalSec = demo.intervalMinSec = demo.intervalMaxSec = 604800;
        demo.durationSec = demo.durationMinSec = demo.durationMaxSec = 86400;
        demo.randomInterval = demo.randomDuration = false;
    }
    for (auto& mask : show.masks) mask = (1u << FrameCount) - 1;
    for (int i=0; i<TickerCount; ++i) {
        std::snprintf(show.marketTickers[i].symbol, sizeof(show.marketTickers[i].symbol), "ABCDEFGHIJKLMNO%d", i);
        std::snprintf(show.cryptoTickers[i].symbol, sizeof(show.cryptoTickers[i].symbol), "BCDEFGHIJKLMNOP%d", i);
        show.marketTickers[i].enabled = show.cryptoTickers[i].enabled = true;
        for (int j=0; j<TickerDisplayNameMax; ++j) {
            show.cryptoTickers[i].displayName[j] = '\\';
            show.marketTickers[i].displayName[j] = '"';
        }
        show.cryptoTickers[i].displayName[TickerDisplayNameMax] = show.marketTickers[i].displayName[TickerDisplayNameMax] = 0;
    }
    show.weatherLocation = string(80, 'A');
    show.font = 11;
    show.hour12 = true;
    show.forceFrame = 8;
    for (int i=1; i<6; ++i) scenes[i] = {uint8_t(5+i%5), now, uint32_t(100+i)};
    configure(0);
    advance(500);
    expectSynchronized(11);
    for (int i=1; i<6; ++i) {
        const auto& assigned = devices[i].cfg.assignedShow;
        assert(assigned.galleryUrl == show.galleryUrl && assigned.hour12 && assigned.forceFrame == 8);
        assert(assigned.weatherLocation == show.weatherLocation && assigned.masks[5] == (1u << FrameCount) - 1);
        assert(!strcmp(assigned.cryptoTickers[9].symbol, show.cryptoTickers[9].symbol));
        assert(!strcmp(assigned.marketTickers[9].displayName, show.marketTickers[9].displayName));
    }
    assert(maxPacket < 1472);

    Datagram clean = previous("configPart",1,"\"section\":\"base\"");
    // Valid sections of a newer snapshot in reverse order must not
    // become visible until the missing base section can be validated.
    for (const char* name : {"woprCommand","dharma","names","tickers","timings2","timings1","base"}) {
        auto part = previous("configPart",1, name);
        auto* revised = cJSON_Parse(part.json.c_str());
        assert(revised);
        auto* rev = cJSON_GetObjectItem(revised, "revision");
        cJSON_SetNumberValue(rev, rev->valuedouble + 1);
        if (string(name) == "base")
            cJSON_SetNumberValue(cJSON_GetObjectItem(cJSON_GetObjectItem(revised, "data"), "font"), 7);
        auto* printed = cJSON_PrintUnformatted(revised);
        assert(printed);
        part.json = printed;
        cJSON_free(printed);
        cJSON_Delete(revised);
        if (string(name) == "base") clean = part;
        else devices[1].inbox.push_back(part);
    }
    for (const string& corrupted : {"[" + string(600,'[') + "]", clean.json + "garbage",
                                    clean.json + string(3200,' ')}) {
        auto bad = clean;
        bad.json = corrupted;
        devices[1].inbox.push_back(bad);
    }
    clean.port = hardware::htons(1234);
    devices[1].inbox.push_back(clean);
    clean.port = hardware::htons(45260);
    clean.from = 2;
    devices[1].inbox.push_back(clean);
    advance(50);
    expectSynchronized(11);
    assert(devices[1].writes == 4);
    clean.from = 0;
    devices[1].inbox.push_back(clean);
    advance(30);
    assert(devices[1].cfg.assignedShow.font == 7 && devices[1].writes == 5);

    // Exercise both sides of a rolling 2.0/2.1 update. A legacy slave gets a
    // five-demo projection, while a new slave maps legacy kind 6 back to blank.
    legacyPanel6 = true;
    devices[5].lan = false;
    advance(30);
    devices[5].lan = true;
    scenes[5] = {8, now, 10};
    advance(2000);
    assert(api[0].synced(6));
    active = 5;
    assert(api[5].scene(s) && s.kind == 0 && devices[5].cfg.assignedShow.font == 0);
    auto oldFormat = previous("config",5);
    auto* legacy = cJSON_Parse(oldFormat.json.c_str());
    const auto* projection = cJSON_GetObjectItem(legacy, "show");
    assert(cJSON_GetArraySize(cJSON_GetObjectItem(projection, "demos")) == 5);
    assert(!cJSON_GetObjectItem(projection, "forceFrame"));
    cJSON_Delete(legacy);
    show.masks[5] = 0;
    configure(0);
    scenes[5] = {BlankFrame, now, 0};
    advance(150);
    assert(api[0].synced(6) && api[5].scene(s) && s.kind == BlankFrame);
    show.forceFrame = -1;
    scenes[2] = {2, now, 54321};
    configure(0);
    advance(150);
    Scene before{};
    assert(api[2].scene(before) && before.kind == 2 && before.seed == 54321);
    dropPanel3State = true;
    show.weatherLocation = "Tampa";
    configure(0);
    advance(800);
    assert(api[0].synced(3) && devices[2].cfg.assignedShow.weatherLocation == "Tampa");
    assert(api[2].scene(s) && s.kind == 2 && s.startedMs == before.startedMs && s.seed == before.seed);
    advance(4400);
    // Another config just before state expiry must not extend the old scene's lifetime.
    show.font = 3;
    configure(0);
    advance(450);
    assert(api[0].synced(3) && api[2].master() && !api[2].scene(s));
    dropPanel3State = false;
    advance(600);
    assert(api[2].scene(s) && s.kind == 2 && s.seed == before.seed);
    dropPanel3State = true;
    show.forceFrame = 7;
    configure(0);
    advance(200);
    assert(api[0].synced(3) && !api[2].scene(s));  // New policy requires weather immediately.

    // Different monotonic origins, asymmetric 10–40 ms LAN delays, packet loss,
    // mixed 2.0/2.2 peers, and a rolling replacement partway through a countdown.
    for (int i=1; i<6; ++i) devices[i].lan = false;
    advance(100);
    varyingClocks = true;
    previousPanel5 = true;
    dropPanel3State = false;
    for (int i=1; i<6; ++i) devices[i].lan = true;
    for (auto& mask : show.masks) mask = 1023;
    show.forceFrame = -1;
    configure(0);
    for (auto& scene : scenes) scene = {0, now, 0};
    advance(2400);
    const uint32_t start = now;
    for (auto& scene : scenes) scene = {DharmaFrame, start, 481516, 3700};
    dropNextDharma = true;
    advance(70);
    active = 1;
    assert(api[1].scene(s) && s.kind == 0);
    for (active=2; active<=3; ++active) {
        assert(api[active].scene(s) && s.kind == DharmaFrame && s.seed == 481516 && s.durationMs == 3700);
        assert(std::abs(int(hardware::millis()-s.startedMs)-int(now-start)) <= 10);
    }
    active = 4;
    assert(api[4].scene(s) && s.kind == 0 && devices[4].cfg.assignedShow.masks[0] == 511);
    assert(previous("configPart",4,"\"section\":\"tickers\"").json.find("displayName") == string::npos);
    active = 5;
    assert(api[5].scene(s) && s.kind == 0); // 2.0 fallback
    advance(50);
    active = 1;
    assert(api[1].scene(s) && s.kind == DharmaFrame && hardware::millis()-s.startedMs < cluster::DharmaCueLeadMs);
    // An opening packet was lost, but all new panels now know the common cue
    // ahead of its first visible frame. Compare their independently mapped times.
    int64_t earliest = INT64_MAX, latest = 0;
    for (active=1; active<=3; ++active) {
        assert(api[active].scene(s));
        auto localAge = hardware::millis() - s.startedMs;
        int64_t firstFrame = elapsed + cluster::DharmaCueLeadMs - localAge;
        earliest = std::min(earliest, firstFrame);
        latest = std::max(latest, firstFrame);
    }
    assert(latest-earliest <= 10 && std::abs(latest-(elapsed+cluster::DharmaCueLeadMs-(now-start))) <= 10);
    // A 2.2 blank remains blank in 2.3, despite sharing the numeric code for DHARMA.
    scenes[4] = {BlankFrame, now, 0};
    advance(80);
    active = 4;
    assert(api[4].scene(s) && s.kind == BlankFrame);
    scenes[4] = scenes[0];
    devices[4].lan = devices[5].lan = false;
    advance(650);
    active = 1;
    assert(api[1].scene(s) && s.kind == DharmaFrame && s.durationMs == 3700);
    assert(std::abs(int(hardware::millis()-s.startedMs)-int(now-start)) <= 10);
    legacyPanel6 = previousPanel5 = false;
    devices[4].lan = devices[5].lan = true;
    advance(1100);
    for (active=1; active<6; ++active) {
        assert(api[active].scene(s) && s.kind == DharmaFrame && s.durationMs == 3700);
        assert(s.seed == scenes[0].seed && devices[active].cfg.slot == active+1);
        assert(std::abs(int(hardware::millis()-s.startedMs)-int(now-start)) <= 10);
    }
    advance(3700 + cluster::DharmaCueLeadMs - (now-start));
    for (auto& scene : scenes) scene = {0, now, 0};
    dropPanel3State = true;
    advance(120);
    active = 2;
    assert(api[2].master() && !api[2].scene(s)); // Countdown still ends locally if its exit packet is lost.
    dropPanel3State = false;
    for (auto& scene : scenes) scene = {DharmaFrame, now, 42, 0};
    advance(7000);
    active = 2;
    assert(api[2].scene(s) && s.kind == DharmaFrame && s.durationMs == 0 && s.seed == 42);

    // Hold WOPR while one panel still negotiates the real 2.3 format.
    // Its six-part assignment, clock fallback and numeric blank remain usable.
    devices[3].lan = false;
    advance(100);
    v23Panel4 = true;
    devices[3].lan = true;
    for (auto& mask : show.masks) mask = (1u << FrameCount) - 1;
    show.forceFrame = WoprCommandFrame;
    show.demos[WoprCommandFrame-1].intervalSec = 113;
    configure(0);
    for (auto& scene : scenes) scene = {WoprCommandFrame, now, 9876, 0};
    advance(2400);
    for (active=1; active<6; ++active) {
        assert(api[active].scene(s));
        const auto& cfg = devices[active].cfg.assignedShow;
        if (active == 3) {
            assert(cfg.forceFrame == -1 && cfg.masks[0] == 1023 && s.kind == 0);
            assert(cfg.demos[DharmaFrame-1].intervalSec == show.demos[DharmaFrame-1].intervalSec);
            assert(!strcmp(cfg.marketTickers[0].displayName, show.marketTickers[0].displayName));
        } else {
            assert(cfg.forceFrame == WoprCommandFrame && cfg.demos[WoprCommandFrame-1].intervalSec == 113);
            assert(s.kind == WoprCommandFrame && s.seed == 9876 && !s.durationMs);
        }
    }
    // A V2.3 panel with clock disabled must see blank code 10 with no cue
    // duration. The current decoder also maps that old master's 10 to blank.
    show.masks[3] &= ~1u;
    configure(0);
    advance(600);
    active = 3;
    assert(api[3].scene(s) && s.kind == BlankFrame);
    auto oldBlank = previous("state", 3);
    assert(oldBlank.json.find("\"kind\":10") != string::npos && oldBlank.json.find("durationMs") == string::npos);
    // A capable replacement joins during an existing WOPR run at its current
    // phase. Dropped opening/exit cues also exercise retry and local expiry.
    devices[3].lan = false;
    advance(100);
    show.forceFrame = -1;
    configure(0);
    advance(600);
    const uint32_t woprStart = now;
    for (auto& scene : scenes) scene = {WoprCommandFrame, now, 6543, 2700};
    dropNextWopr = true;
    advance(130);
    active = 1;
    assert(!dropNextWopr && api[1].scene(s) && s.seed == 6543 && s.durationMs == 2700);
    assert(hardware::millis() - s.startedMs < cluster::GroupCueLeadMs);
    v23Panel4 = false;
    devices[3].lan = true;
    advance(1600);
    for (active=1; active<6; ++active) {
        assert(api[active].scene(s) && s.kind == WoprCommandFrame && s.seed == 6543 && s.durationMs == 2700);
        assert(std::abs(int(hardware::millis()-s.startedMs) - int(now-woprStart)) <= 10);
    }
    advance(2700 + cluster::GroupCueLeadMs - (now - woprStart));
    for (auto& scene : scenes) scene = {0, now, 0};
    dropPanel3State = true;
    advance(100);
    active = 2;
    assert(api[2].master() && !api[2].scene(s));
    assert(maxPacket <= 1472);
    std::printf("Six-node protocol suite passed. Largest settings datagram: %zu bytes.\n",maxPacket);
}
