#include "connectivity.h"
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <atomic>

namespace net {
namespace {
char nodeId[13], host[20], apName[20], key[13];
bool lan = false, ap = false, ota = false, mdns = false;
uint32_t disconnectedSince, connectedSince, lastAttempt, lastApTry;
String activeOtaKey;
IPAddress lanAddress;
TaskHandle_t probeTask = nullptr;
std::atomic<uint32_t> networkGeneration{0};
std::atomic<int> internet{0};  // unknown, reachable, failed

void probeWorker(void*) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(60000));
        const auto generation = networkGeneration.load();
        if (WiFi.status() != WL_CONNECTED) continue;
        NetworkClient tcp;
        HTTPClient http;
        http.setConnectTimeout(2500);
        http.setTimeout(3000);
        http.setReuse(false);
        int status = 0;
        if (http.begin(tcp, "http://connectivitycheck.gstatic.com/generate_204")) {
            status = http.GET();
            http.end();
        }
        if (generation == networkGeneration.load()) internet.store(status == 204 ? 1 : 2);
    }
}

void makeIdentity() {
    uint8_t mac[6]{};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(nodeId, sizeof(nodeId), "%02X%02X%02X%02X%02X%02X", mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
    snprintf(host, sizeof(host), "vfd-%s", nodeId);
    for (char& c : host) if (c >= 'A' && c <= 'F') c += 'a' - 'A';
    snprintf(apName, sizeof(apName), "VFD-%s", nodeId);
}

void loadSetupKey() {
    Preferences identity;
    bool opened = identity.begin("vfd-identity", false);
    String saved = opened ? identity.getString("setup", "") : String();
    if (saved.length() == sizeof(key) - 1) saved.toCharArray(key, sizeof(key));
    else {
        constexpr char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
        for (size_t i = 0; i < sizeof(key)-1; ++i) key[i] = alphabet[esp_random() % (sizeof(alphabet)-1)];
        key[sizeof(key)-1] = 0;
        if (!opened || !identity.putString("setup", key)) Serial.println("Setup key is temporary: NVS unavailable.");
    }
    if (opened) identity.end();
}

void enableAp() {
    lastApTry = millis();
    ap = WiFi.softAP(apName, key);
    if (ap) Serial.printf("Setup Wi-Fi %s | http://%s/\n", apName, WiFi.softAPIP().toString().c_str());
}

void stopLanServices() {
    if (ota) ArduinoOTA.end();
    if (mdns) MDNS.end();
    ota = mdns = false;
    activeOtaKey = "";
    networkGeneration.fetch_add(1);
    internet.store(0);
}

void updateOta(const String& password) {
    if (activeOtaKey == password) return;
    if (ota) {
        ArduinoOTA.end();
        if (mdns) MDNS.disableArduino();
    }
    ota = !password.isEmpty();
    if (ota) {
        ArduinoOTA.setMdnsEnabled(false);
        ArduinoOTA.setHostname(host);
        ArduinoOTA.setPassword(password.c_str());
        ArduinoOTA.begin();
        if (mdns) MDNS.enableArduino(3232, true);
    }
    activeOtaKey = password;
}

void join(const UnitSettings& c) {
    lastAttempt = millis();
    WiFi.setMinSecurity(c.password.isEmpty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA_PSK);
    WiFi.begin(c.ssid.c_str(), c.password.isEmpty() ? nullptr : c.password.c_str());
}
}

void begin(const UnitSettings& c) {
    WiFi.persistent(false);
    makeIdentity();
    WiFi.setHostname(host);
    // Enable the radio before generating the first-boot key from the hardware RNG.
    WiFi.mode(WIFI_STA);
    loadSetupKey();
    WiFi.setAutoReconnect(false);
    Serial.printf("\nVFD  %s.local  |  Setup Wi-Fi key: %s\n", host, key);
    xTaskCreate(probeWorker, "internet-check", 4608, nullptr, 1, &probeTask);
    disconnectedSince = millis();
    if (c.ssid.isEmpty()) enableAp(); else join(c);
}

void changeWifi(const UnitSettings& c) {
    stopLanServices();
    lan = false;
    WiFi.disconnect(false, false);
    disconnectedSince = millis();
    if (c.ssid.isEmpty()) { if (!ap) enableAp(); }
    else join(c);
}

void tick(const UnitSettings& c) {
    const uint32_t now = millis();
    bool connected = !c.ssid.isEmpty() && WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress();
    if (connected && (!lan || lanAddress != WiFi.localIP())) {
        if (lan) stopLanServices();
        connectedSince = now;
        lan = true;
        lanAddress = WiFi.localIP();
        mdns = MDNS.begin(host);
        if (mdns) MDNS.addService("http", "tcp", 80);
        if (probeTask) xTaskNotifyGive(probeTask);
        Serial.printf("LAN http://%s/  http://%s.local/\n", lanAddress.toString().c_str(), host);
    } else if (!connected && lan) {
        stopLanServices();
        lan = false;
        disconnectedSince = now;
        if (!c.ssid.isEmpty()) join(c);
    }
    if (lan) {
        // Leave enough overlap to let the setup browser see the new DHCP address.
        if (ap && now-connectedSince >= 30000 && WiFi.softAPdisconnect(true)) ap = false;
        updateOta(c.otaPassword);
        if (ota) ArduinoOTA.handle();
        return;
    }
    if (!ap && (c.ssid.isEmpty() || now-disconnectedSince >= 15000) && now-lastApTry >= 1000)
        enableAp();
    if (!c.ssid.isEmpty() && now-lastAttempt >= 30000) join(c);
}

bool online() { return lan; }
bool accessPoint() { return ap; }
const char* id() { return nodeId; }
const char* hostname() { return host; }
const char* setupName() { return apName; }
const char* setupKey() { return key; }
const char* internetStatus() {
    if (!lan) return "No LAN";
    if (!probeTask) return "Probe unavailable";
    const int result = internet.load();
    return result == 1 ? "Reachable" : result == 2 ? "Probe failed" : "Checking";
}
}
