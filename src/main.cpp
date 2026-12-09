#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_app_desc.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_random.h>
#include <esp_sntp.h>
#include <time.h>

#include "cluster.h"
#include "connectivity.h"
#include "content.h"
#include "gfx/dharma.h"
#include "gfx/wopr_command.h"
#include "panel.h"
#include "scheduler.h"
#include "settings.h"
#include "webui.h"

// A settings transaction validates both the local and last assigned show on this task.
SET_LOOP_TASK_STACK_SIZE(24 * 1024);

namespace {
constexpr char Version[] = "2.4.1";
constexpr char Json[] = "application/json";
constexpr const char* SceneNames[] = {"Clock","Matrix","WarGames","Market ticker","Game of Life","Immanence","Crypto ticker","Weather","Breaking news","DHARMA","WOPR Command","Blank"};
static_assert(sizeof(SceneNames)/sizeof(*SceneNames) == BlankFrame + 1, "Scene names must cover every frame");
WebServer server(80);
UnitSettings config;
ShowScheduler scheduler;
String activeTz, configWarning;
bool ntpRunning = false, wifiChangePending = false, dirtyFrame = true;
uint32_t wifiChangeTime = 0;
const char* visibleScene = "Starting";
char bootId[9], buildSha[65];
uint32_t imageBytes;

const ShowSettings& activeShow() {
    return config.role == Role::Slave && config.slot >= 2 ? config.assignedShow : config.show;
}

bool readTime(tm& local) {
    time_t now = time(nullptr);
    return now >= 1704067200 && localtime_r(&now, &local);
}

void updateTimeSource() {
    const auto& show = activeShow();
    bool wantNtp = net::online() && (config.role != Role::Slave || (config.slot >= 2 && show.slaveNtp));
    if (wantNtp != ntpRunning) {
        if (wantNtp) configTzTime(show.timezone.c_str(), "time.cloudflare.com", "pool.ntp.org", "time.google.com");
        else esp_sntp_stop();
        ntpRunning = wantNtp;
    }
    if (activeTz != show.timezone) {
        setenv("TZ", show.timezone.c_str(), 1);
        tzset();
        activeTz = show.timezone;
        dirtyFrame = true;
    }
}

void jsonResponse(int code, cJSON* object) {
    char* data = object ? cJSON_PrintUnformatted(object) : nullptr;
    server.send(data ? code : 503, Json, data ? data : "{\"error\":\"Memory unavailable\"}");
    if (data) cJSON_free(data);
    cJSON_Delete(object);
}

void fail(int code, const String& message) {
    cJSON* reply = cJSON_CreateObject();
    cJSON_AddStringToObject(reply, "error", message.c_str());
    jsonResponse(code, reply);
}

bool authorized() {
    server.sendHeader("Cache-Control","no-store");
    if (net::accessPoint() && server.client().localIP() == WiFi.softAPIP()) return true;
    const char* password = config.otaPassword.isEmpty() ? "admin" : config.otaPassword.c_str();
    if (server.authenticate("admin", password)) return true;
    server.requestAuthentication(DIGEST_AUTH, net::hostname(), "Username: admin. Use this panel's OTA password, or admin if OTA is disabled.");
    return false;
}

void identity() {
    cJSON* reply = cJSON_CreateObject();
    cJSON_AddStringToObject(reply, "deviceId", net::id());
    cJSON_AddStringToObject(reply, "buildSha", buildSha);
    cJSON_AddStringToObject(reply, "bootId", bootId);
    cJSON_AddStringToObject(reply, "version", Version);
    server.sendHeader("Cache-Control","no-store");
    jsonResponse(200, reply);
}

void status() {
    if (!authorized()) return;
    cJSON* root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "id", net::id());
    cJSON_AddStringToObject(root, "version", Version);
    cJSON_AddStringToObject(root, "role", roleName(config.role));
    cJSON_AddNumberToObject(root, "slot", config.role == Role::Master ? 1 : config.role == Role::Slave ? config.slot : 0);
    const String ip = net::online() ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
    cJSON_AddStringToObject(root, "ip", ip.c_str());
    cJSON_AddStringToObject(root, "network", net::online() ? config.ssid.c_str() : net::setupName());
    cJSON_AddStringToObject(root, "otaHost", (String(net::hostname()) + ".local").c_str());
    cJSON_AddBoolToObject(root, "ap", net::accessPoint() && !net::online());
    cJSON_AddBoolToObject(root, "masterOnline", cluster::masterOnline());
    cJSON_AddStringToObject(root, "internet", net::internetStatus());
    cJSON_AddStringToObject(root, "scene", visibleScene);
    cJSON_AddStringToObject(root, "galleryStatus", content::galleryStatus());
    cJSON_AddStringToObject(root, "warning", configWarning.c_str());
    const esp_partition_t* slot = esp_ota_get_next_update_partition(nullptr);
    constexpr uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    cJSON* memory = cJSON_AddObjectToObject(root, "memory");
    cJSON_AddNumberToObject(memory, "imageBytes", imageBytes);
    cJSON_AddNumberToObject(memory, "otaSlotBytes", slot ? slot->size : 0);
    cJSON_AddNumberToObject(memory, "freeInternalBytes", heap_caps_get_free_size(internal));
    cJSON_AddNumberToObject(memory, "largestInternalBlockBytes", heap_caps_get_largest_free_block(internal));
    cJSON_AddNumberToObject(memory, "freePsramBytes", ESP.getFreePsram());
    cJSON_AddNumberToObject(memory, "totalPsramBytes", ESP.getPsramSize());
    tm local{};
    char current[16] = "--:--:--";
    if (readTime(local)) strftime(current, sizeof(current), activeShow().hour12 ? "%I:%M:%S %p" : "%H:%M:%S", &local);
    cJSON_AddStringToObject(root, "time", current);
    cJSON* peers = cJSON_AddArrayToObject(root, "peers");
    if (config.role == Role::Master) for (int i = 0; i < 5; ++i) {
        cJSON* p = cJSON_CreateObject();
        cJSON_AddItemToArray(peers, p);
        cJSON_AddNumberToObject(p, "slot", i + 2);
        cJSON_AddStringToObject(p, "ip", config.slaveIps[i].c_str());
        cJSON_AddBoolToObject(p, "online", cluster::peerOnline(i+2));
        cJSON_AddBoolToObject(p, "synced", cluster::peerSynced(i+2));
    }
    jsonResponse(200, root);
}

void saveConfig() {
    if (!authorized()) return;
    if (!server.header("Content-Type").startsWith(Json)) { fail(415,"Send application/json"); return; }
    String body = server.arg("plain");
    if (body.length() > ConfigJsonMaxBytes) { fail(413, "Settings document is too large"); return; }
    UnitSettings candidate = config;
    String error;
    if (!applyConfigJson(body, candidate, error)) { fail(400,error); return; }
    if (net::online()) {
        const String self = WiFi.localIP().toString();
        if (candidate.role == Role::Slave && candidate.masterIp == self) { fail(400,"This panel cannot be its own master"); return; }
        if (candidate.role == Role::Master) for (const String& ip : candidate.slaveIps)
            if (ip == self) { fail(400,"A slave address matches this master"); return; }
    }
    if (!saveSettings(candidate, error)) { fail(503,error); return; }
    bool changeWifi = config.ssid != candidate.ssid || config.password != candidate.password;
    config = candidate;
    configWarning = "";
    cluster::configure(config);
    scheduler.configure(activeShow(), millis(), config.role != Role::Slave);
    dirtyFrame = true;
    server.send(200, Json, "{\"ok\":true}");
    if (changeWifi) { wifiChangePending = true; wifiChangeTime = millis() + 600; }
}

void startWeb() {
    const char* headers[] = {"Content-Type"};
    server.collectHeaders(headers, 1);
    server.on("/", HTTP_GET, [] {
        if (authorized()) server.send_P(200,"text/html; charset=utf-8", WEB_UI);
    });
    server.on("/api/identity", HTTP_GET, identity);
    server.on("/api/status", HTTP_GET, status);
    server.on("/api/config", HTTP_GET, [] {
        if (authorized()) server.send(200, Json, configJson(config));
    });
    server.on("/api/config", HTTP_POST, saveConfig);
    server.onNotFound([] { fail(404, "Unknown resource"); });
    server.begin();
}

void message(const char* title, const char* detail) {
    panel::clear();
    panel::centered(68, "VFD / 02");
    panel::centered(112, title);
    panel::centered(142, detail);
}

void render(uint32_t now) {
    static uint32_t lastFrame = 0;
    static time_t clockFrameTime = -1;
    static uint32_t lastDharmaSeed = 0;
    static bool drewSettledDharma = false;
    if (!dirtyFrame && now-lastFrame < 40) return;
    lastFrame = now;
    if (!net::online()) {
        if (net::accessPoint()) {
            visibleScene = "Wi-Fi setup";
            panel::setupScreen(net::setupName(), WiFi.softAPIP().toString().c_str(), net::setupKey());
        } else {
            visibleScene = "Joining Wi-Fi";
            message(visibleScene, "Setup AP in 15 sec");
        }
    } else if (net::accessPoint()) {
        visibleScene = "Joined Wi-Fi";
        message("OPEN ON YOUR LAN", WiFi.localIP().toString().c_str());
    } else if (config.role == Role::Slave && config.slot < 2) {
        visibleScene = "Awaiting master";
        message(visibleScene, WiFi.localIP().toString().c_str());
    } else {
        const int pos = config.role == Role::Slave ? config.slot-1 : 0;
        cluster::Scene s = scheduler.scenes[pos];
        if (config.role == Role::Slave) {
            cluster::Scene remote;
            if (cluster::slaveScene(remote)) s = remote;
        }
        const uint32_t elapsed = now-s.startedMs;
        // Keep the current framebuffer on the glass while peers receive the shared cue.
        if ((s.kind == DharmaFrame || s.kind == WoprCommandFrame) && elapsed < cluster::GroupCueLeadMs) return;
        if (s.kind == DharmaFrame) {
            const bool settled = elapsed - cluster::GroupCueLeadMs >= dharma::SettleMs;
            if (settled && drewSettledDharma && !dirtyFrame && visibleScene == SceneNames[DharmaFrame] &&
                s.seed == lastDharmaSeed) return;
            drewSettledDharma = settled;
            lastDharmaSeed = s.seed;
        }
        if (s.kind == 0) {
            const time_t epoch = time(nullptr);
            if (!dirtyFrame && visibleScene == SceneNames[0] && epoch == clockFrameTime) return;
            clockFrameTime = epoch;
        }
        visibleScene = SceneNames[s.kind <= BlankFrame ? s.kind : BlankFrame];
        switch (s.kind) {
        case 0: {
            tm local{};
            bool valid = readTime(local);
            panel::clock(valid ? &local : nullptr, config.role == Role::Standalone ? -1 : pos, activeShow().font, activeShow().hour12);
            break;
        }
        case 1: panel::matrix(elapsed); break;
        case 2: panel::wargames(elapsed); break;
        case 3: content::ticker(elapsed, pos); break;
        case 4: panel::life(elapsed); break;
        case 5: content::gallery(elapsed, s.seed); break;
        case 6: content::ticker(elapsed, pos, true); break;
        case 7: content::weather(elapsed); break;
        case 8: content::news(elapsed, pos); break;
        case DharmaFrame:
            dharma::draw(elapsed - cluster::GroupCueLeadMs, s.seed, config.role == Role::Standalone ? -1 : pos);
            break;
        case WoprCommandFrame:
            wopr_command::draw(elapsed - cluster::GroupCueLeadMs, s.seed, pos, s.durationMs);
            break;
        default: panel::clear();
        }
    }
    panel::present();
    dirtyFrame = false;
}
}

void setup() {
    Serial.begin(115200);
    panel::begin();
    // Verify the image once during VFD warm-up so opening the status page cannot stall playback.
    imageBytes = ESP.getSketchSize();
    if (!loadSettings(config, configWarning)) Serial.println(configWarning);
    net::begin(config);
    snprintf(bootId, sizeof(bootId), "%08lx", (unsigned long) esp_random());
    const uint8_t* sha = esp_app_get_description()->app_elf_sha256;
    for (size_t i = 0; i < 32; ++i) snprintf(buildSha + i*2, 3, "%02x", sha[i]);
    cluster::configure(config);
    scheduler.configure(activeShow(), millis(), config.role != Role::Slave);
    content::begin();
    startWeb();
}

void loop() {
    const uint32_t now = millis();
    if (wifiChangePending && int32_t(now - wifiChangeTime) >= 0) {
        wifiChangePending = false;
        net::changeWifi(config);
    }
    net::tick(config);
    panel::service();
    server.handleClient();
    updateTimeSource();
    scheduler.tick(activeShow(), millis());
    cluster::tick(net::online(), config, scheduler.scenes);
    if (cluster::consumeAssignmentChange()) {
        scheduler.configure(activeShow(), millis(), config.role != Role::Slave);
        updateTimeSource();
        dirtyFrame = true;
    }
    const int pos = config.role == Role::Slave && config.slot >= 2 ? config.slot-1 : 0;
    const bool assigned = config.role != Role::Slave || config.slot >= 2;
    content::tick(activeShow(), assigned ? activeShow().masks[pos] : 0);
    render(millis());
    delay(1);
}
