#include "live_gallery.h"
#include "clip_format.h"
#include "../panel.h"
#include <WiFi.h>
#include <atomic>
#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <esp_random.h>
#include <strings.h>

namespace {
constexpr size_t originLength = 192;
using Clip = clip_format::BufferedClip;
struct Request {
    char origin[originLength]{};
    uint32_t generation = 0;
    uint32_t seed = 0;
    bool enabled = false;
};

// Only these two objects cross threads. The renderer owns the current clip until
// a complete replacement arrives. No PSRAM allocations or frees occur under the lock.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Request wanted;
Clip ready;
Clip playing;
TaskHandle_t worker = nullptr;
String currentOrigin;
bool currentEnabled = false;
bool seenScene = false;
uint32_t previousSeed = 0;
uint32_t previousElapsed = 0;
enum class State { Idle, WaitingWifi, WaitingTime, Fetching, Ready, NetworkError, Missing, Busy, Limited, Rejected };
std::atomic<State> state(State::Idle);
std::atomic<bool> hasClip(false);

bool readBytes(esp_http_client_handle_t client, uint8_t* dest, size_t remaining, uint32_t start) {
    return clip_format::readFully(dest, remaining,
        [client](uint8_t* out, int n) { return esp_http_client_read(client, reinterpret_cast<char*>(out), n); },
        [start]() { return millis() - start >= 20000; });
}
esp_err_t observeHeader(esp_http_client_event_t* event) {
    if (event->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(event->header_key, "Content-Type")) {
        *static_cast<bool*>(event->user_data) = !strcasecmp(event->header_value, "application/octet-stream");
    }
    return ESP_OK;
}
State readClip(esp_http_client_handle_t client, Clip& clip, const bool& binaryType) {
    if (esp_http_client_open(client, 0) != ESP_OK) return State::NetworkError;
    const int64_t length = esp_http_client_fetch_headers(client);
    int status = esp_http_client_get_status_code(client);
    if (status == 404 || status == 501) return State::Missing;
    if (status == 202 || status == 503) return State::Busy;
    if (status == 429) return State::Limited;
    if (status != 200) return State::NetworkError;
    if (!binaryType || length < 17 || length > int64_t(clip_format::maxBytes + clip_format::headerBytes))
        return State::Rejected;
    uint8_t header[clip_format::headerBytes];
    const uint32_t start = millis();
    if (!readBytes(client, header, sizeof(header), start) ||
        !clip_format::decode(header, sizeof(header), length, clip)) return State::Rejected;
    size_t bytes = clip.size();
    clip.pixels = static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    return clip.pixels && readBytes(client, clip.pixels, bytes, start) ? State::Ready : State::Rejected;
}
State download(const Request& request, Clip& clip) {
    char url[originLength + 40];
    snprintf(url, sizeof(url), "%s/v1/clip?seed=%lu", request.origin, (unsigned long)request.seed);
    bool binaryType = false;
    esp_http_client_config_t cfg{};
    cfg.url = url;
    cfg.timeout_ms = 3500;
    cfg.disable_auto_redirect = true;
    cfg.event_handler = observeHeader;
    cfg.user_data = &binaryType;
    if (!strncmp(request.origin, "https://", 8)) cfg.crt_bundle_attach = esp_crt_bundle_attach;
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return State::NetworkError;
    esp_http_client_set_header(client, "Accept", "application/octet-stream");
    State result = readClip(client, clip, binaryType);
    esp_http_client_cleanup(client);
    return result;
}
void run(void*) {
    uint32_t previousGen = 0, previousRequest = 0, attemptedAt = 0, retryMs = 0;
    bool attempted = false, complete = false;
    for (;;) {
        Request req;
        portENTER_CRITICAL(&lock);
        req = wanted;
        portEXIT_CRITICAL(&lock);
        bool newSource = !attempted || previousGen != req.generation;
        bool due = newSource || (complete ? previousRequest != req.seed : millis() - attemptedAt >= retryMs);
        if (req.enabled && WiFi.status() != WL_CONNECTED) {
            state.store(State::WaitingWifi);
        } else if (req.enabled && !strncmp(req.origin, "https://", 8) && time(nullptr) < 1704067200) {
            state.store(State::WaitingTime);
        } else if (req.enabled && due) {
            previousGen = req.generation;
            previousRequest = req.seed;
            attempted = true;
            Clip incoming;
            state.store(State::Fetching);
            State outcome = download(req, incoming);
            complete = outcome == State::Ready;
            attemptedAt = millis();
            retryMs = 15000;
            if (outcome == State::Busy) retryMs = 4000;
            if (outcome == State::Missing) retryMs = 900000;
            if (outcome == State::Limited) retryMs = 300000;
            portENTER_CRITICAL(&lock);
            if (wanted.enabled && wanted.generation == req.generation) {
                if (complete) {
                    incoming = clip_format::exchange(ready, incoming);
                    hasClip.store(true);
                }
                state.store(outcome);
            }
            portEXIT_CRITICAL(&lock);
            free(incoming.pixels);
        } else if (req.enabled && complete) {
            state.store(State::Ready);
        }
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
    }
}
bool adopt() {
    Clip old;
    portENTER_CRITICAL(&lock);
    if (ready.pixels) {
        old = clip_format::exchange(playing, clip_format::exchange(ready));
    }
    portEXIT_CRITICAL(&lock);
    free(old.pixels);
    return playing.pixels != nullptr;
}
}

void live_gallery::configure(const String& origin, bool enabled) {
    enabled = enabled && origin.length() > 0 && origin.length() < originLength;
    if (enabled != currentEnabled || origin != currentOrigin) {
        const bool sourceChanged = origin != currentOrigin;
        currentOrigin = origin;
        currentEnabled = enabled;
        Request change;
        currentOrigin.toCharArray(change.origin, sizeof(change.origin));
        change.seed = esp_random();
        change.enabled = enabled;
        Clip obsolete;
        portENTER_CRITICAL(&lock);
        change.generation = wanted.generation + 1;
        wanted = change;
        if (sourceChanged) {
            obsolete = clip_format::exchange(ready);
            hasClip.store(false);
        }
        state.store(State::Idle);
        portEXIT_CRITICAL(&lock);
        free(obsolete.pixels);
        if (sourceChanged) {
            free(playing.pixels);
            playing = {};
        }
        seenScene = false;
        if (worker) xTaskNotifyGive(worker);
    }
    static bool attempted = false;
    static uint32_t attemptedAt = 0;
    if (enabled && !worker && (!attempted || millis() - attemptedAt > 60000)) {
        attempted = true;
        attemptedAt = millis();
        xTaskCreate(run, "vfd-gallery", 6144, nullptr, 1, &worker);
    }
}

const char* live_gallery::status() {
    if (!currentEnabled) return "Gallery fetch disabled";
    bool cached = hasClip.load();
    switch (state.load()) {
    case State::WaitingWifi: return cached ? "Offline / cached art" : "Waiting for Wi-Fi";
    case State::WaitingTime: return cached ? "Waiting for time / cached art" : "Waiting for time for HTTPS";
    case State::Fetching: return cached ? "Fetching / cached art ready" : "Fetching first clip";
    case State::Ready: return "Source clip ready";
    case State::NetworkError: return cached ? "Source unreachable / cached art" : "Source unreachable / local art";
    case State::Missing: return cached ? "API unavailable / cached art" : "API unavailable / local art";
    case State::Busy: return cached ? "Source busy / cached art" : "Source preparing / local art";
    case State::Limited: return cached ? "Rate limited / cached art" : "Rate limited / local art";
    case State::Rejected: return cached ? "Clip rejected / cached art" : "Clip rejected / local art";
    default: return cached ? "Cached art ready" : "Waiting for source";
    }
}

bool live_gallery::draw(uint32_t elapsedMs, uint32_t seed) {
    if (!currentEnabled) return false;
    const bool newScene = !seenScene || previousSeed != seed || elapsedMs < previousElapsed;
    previousSeed = seed;
    previousElapsed = elapsedMs;
    seenScene = true;
    if (newScene) {
        adopt();
        portENTER_CRITICAL(&lock);
        wanted.seed = seed;
        portEXIT_CRITICAL(&lock);
        if (worker) xTaskNotifyGive(worker);
    }
    // With an active clip, keep it playing until the next scene transition.
    // On a cold start, switch from the procedural fallback as soon as art arrives.
    if (!playing.pixels && !adopt()) return false;
    const size_t stride = playing.stride();
    const uint8_t* data = playing.pixels + playing.frameOffset(elapsedMs);
    const int ox = (panel::Width - playing.width)/2, oy = (panel::Height - playing.height)/2;
    for (int y = 0; y < playing.height; ++y) {
        for (int x = 0; x < playing.width; ++x) {
            if (clip_format::lit(data,stride,x,y)) panel::pixel(ox+x, oy+y);
        }
    }
    return true;
}
