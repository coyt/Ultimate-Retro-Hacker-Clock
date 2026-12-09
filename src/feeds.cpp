#include "feeds.h"
#include "settings.h"

#include <Arduino.h>
#include <WiFi.h>
#include <cJSON.h>
#include <cmath>
#include <algorithm>
#include <memory>
#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <esp_random.h>

namespace {
using namespace feeds;
constexpr int cryptoBegin = TickerCount;
constexpr int weatherIndex = TickerCount * 2, newsIndex = weatherIndex + 1, jobCount = newsIndex + 1;
constexpr time_t validEpoch = 1704067200;
constexpr int badData = -2, unknownLocation = -3, unknownSymbol = -4;
struct Job {
    char key[81]{};
    bool enabled = false;
    bool attempted = false;
    uint32_t due = 0;
    Status status;
};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
Job jobs[jobCount];
Quote quotes[TickerCount * 2];
// The display loop owns these rows. The worker owns its request in a fixed
// job slot until that symbol is removed or replaced in the configuration.
struct QuoteRow {
    int job = 0;
    char displayName[TickerDisplayNameMax + 1]{};
};
QuoteRow quoteRows[TickerCount * 2];
Weather currentWeather;
Headlines headlines;
TaskHandle_t worker = nullptr;

struct Body {
    std::unique_ptr<char, decltype(&free)> data{nullptr, free};
    size_t size = 0;
    size_t capacity = 0;
    bool truncated = false;
};
esp_err_t collect(esp_http_client_event_t* event) {
    if (event->event_id == HTTP_EVENT_ON_DATA && event->data_len > 0) {
        auto& body = *static_cast<Body*>(event->user_data);
        const size_t available = body.capacity - body.size;
        const size_t incoming = static_cast<size_t>(event->data_len);
        const size_t length = incoming < available ? incoming : available;
        if (length) memcpy(body.data.get() + body.size, event->data, length);
        body.size += length;
        body.truncated |= length < incoming;
    }
    return ESP_OK;
}

int get(const String& url, size_t limit, Body& body, bool rss = false) {
    body.capacity = limit;
    char* raw = static_cast<char*>(heap_caps_malloc(limit + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!raw) raw = static_cast<char*>(malloc(limit + 1));
    body.data.reset(raw);
    if (!raw) return -1;
    esp_http_client_config_t options{};
    options.url = url.c_str();
    options.timeout_ms = 6000;
    options.crt_bundle_attach = esp_crt_bundle_attach;
    options.disable_auto_redirect = true;
    options.user_agent = "LargeVFD/2.1 (personal clock display)";
    options.event_handler = collect;
    options.user_data = &body;
    esp_http_client_handle_t client = esp_http_client_init(&options);
    if (!client) return -1;
    esp_http_client_set_header(client, "Accept", rss ? "application/rss+xml, application/xml, text/xml" : "application/json");
    esp_http_client_set_header(client, "Accept-Encoding", "identity");
    esp_err_t error = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    raw[body.size] = 0;
    if (status >= 400) return status;
    if (error != ESP_OK || (!rss && body.truncated)) return -1;
    return status > 0 ? status : -1;
}

using Document = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;
int getJson(const String& url, size_t limit, Document& doc) {
    Body body;
    const int status = get(url, limit, body);
    if (status != 200) return status;
    doc.reset(cJSON_ParseWithLength(body.data.get(), body.size + 1));
    return doc ? 200 : badData;
}

String encode(const String& token) {
    String out;
    const char hex[] = "0123456789ABCDEF";
    for (size_t i = 0; i < token.length(); ++i) {
        unsigned char c = token[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_') out += char(c);
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

const cJSON* field(const cJSON* object, const char* key) {
    return cJSON_GetObjectItemCaseSensitive(object, key);
}
bool priceValue(const cJSON* value) {
    return cJSON_IsNumber(value) && std::isfinite(value->valuedouble) &&
           value->valuedouble > 0.0 && value->valuedouble < 1.0e12;
}

bool parseStock(const cJSON* doc, Quote& out) {
    const cJSON* chart = field(doc, "chart");
    const cJSON* result = cJSON_GetArrayItem(field(chart, "result"), 0);
    const cJSON* meta = field(result, "meta");
    const cJSON* series = cJSON_GetArrayItem(field(field(result, "indicators"), "quote"), 0);
    const cJSON* stamp = field(result, "timestamp");
    const cJSON* values = field(series, "close");
    if (!cJSON_IsArray(stamp) || !cJSON_IsArray(values)) return false;
    const cJSON* t = stamp->child;
    const cJSON* v = values->child;
    for (; v && t && out.count < HistoryCount; v = v->next, t = t->next) {
        if (!priceValue(v) || !cJSON_IsNumber(t) || t->valuedouble < validEpoch ||
            t->valuedouble >= 4102444800.0) continue;
        out.price = static_cast<float>(v->valuedouble);
        out.asOf = static_cast<time_t>(t->valuedouble);
        out.close[out.count++] = out.price;
    }
    const cJSON* latest = field(meta, "regularMarketPrice");
    const cJSON* quoteTime = field(meta, "regularMarketTime");
    if (priceValue(latest) && cJSON_IsNumber(quoteTime) &&
        quoteTime->valuedouble >= out.asOf && quoteTime->valuedouble >= validEpoch &&
        quoteTime->valuedouble < 4102444800.0) {
        out.price = static_cast<float>(latest->valuedouble);
        out.asOf = static_cast<time_t>(quoteTime->valuedouble);
    }
    const cJSON* currency = field(meta, "currency");
    if (cJSON_IsString(currency)) strlcpy(out.units, currency->valuestring, sizeof(out.units));
    return out.price > 0 && out.asOf >= validEpoch;
}

bool parseCrypto(const cJSON* doc, Quote& out) {
    const cJSON* errors = field(doc, "error");
    if (!cJSON_IsArray(errors) || cJSON_GetArraySize(errors) > 0) return false;
    const cJSON* result = field(doc, "result");
    if (!cJSON_IsObject(result)) return false;
    const cJSON* series = result->child;
    while (series && !cJSON_IsArray(series)) series = series->next;
    if (!series) return false;
    // Kraken returns only the requested pair and a pagination cursor. Index 4 of
    // each OHLC tuple is its closing price, including the current unfinished bar.
    for (const cJSON* bar = series->child; bar && out.count < HistoryCount; bar = bar->next) {
        const cJSON* t = cJSON_GetArrayItem(bar, 0);
        const cJSON* v = cJSON_GetArrayItem(bar, 4);
        if (!cJSON_IsNumber(t) || t->valuedouble < validEpoch || t->valuedouble >= 4102444800.0 ||
            !cJSON_IsString(v)) continue;
        char* end;
        float price = strtof(v->valuestring, &end);
        if (*end || !std::isfinite(price) || price <= 0 || price >= 1e12f) continue;
        out.close[out.count++] = price;
        out.price = price;
        out.asOf = static_cast<time_t>(t->valuedouble);
    }
    // OHLC timestamps mark the start of each day; retain that distinction in the label.
    strlcpy(out.units, "USD", sizeof(out.units));
    return out.count != 0;
}


int fetchQuote(bool crypto, const char* symbol, Quote& out) {
    String url;
    if (crypto) {
        const String code = strcmp(symbol, "BTC") == 0 ? "XBT" : strcmp(symbol, "DOGE") == 0 ? "XDG" : symbol;
        url = "https://api.kraken.com/0/public/OHLC?pair=" + encode(code) +
              "USD&interval=1440&since=" + String(static_cast<unsigned long>(time(nullptr) - 90LL * 86400));
    } else {
        url = "https://query1.finance.yahoo.com/v8/finance/chart/" + encode(symbol) + "?interval=1d&range=3mo";
    }
    Document doc(nullptr, cJSON_Delete);
    int status = getJson(url, 32768, doc);
    if (status == 404) return unknownSymbol;
    if (status != 200) return status;
    if (crypto) {
        const cJSON* err = cJSON_GetArrayItem(field(doc.get(),"error"),0);
        if (cJSON_IsString(err)) {
            if (strstr(err->valuestring, "Unknown asset pair")) return unknownSymbol;
            if (strstr(err->valuestring, "Rate limit")) return 429;
            return badData;
        }
    }
    return (crypto ? parseCrypto(doc.get(), out) : parseStock(doc.get(), out)) ? 200 : badData;
}

const char* stringField(const cJSON* item, const char* key) {
    const cJSON* v = field(item, key);
    return cJSON_IsString(v) ? v->valuestring : "";
}
bool number(const cJSON* object, const char* key, double low, double high, double& out) {
    const cJSON* v = field(object, key);
    if (!cJSON_IsNumber(v) || !std::isfinite(v->valuedouble) || v->valuedouble < low || v->valuedouble > high) return false;
    out = v->valuedouble;
    return true;
}

struct Place {
    char query[81]{}, name[64]{};
    double lat = 0, lon = 0;
};

bool coordinate(const String& s, double max, double& value) {
    if (s.isEmpty()) return false;
    char* end = nullptr;
    value = strtod(s.c_str(), &end);
    return end && *end == 0 && std::isfinite(value) && fabs(value) <= max;
}
bool countryMatches(const String& token, const cJSON* place) {
    const char* code = stringField(place, "country_code");
    if (token.equalsIgnoreCase("USA") || token.equalsIgnoreCase("United States of America")) return strcmp(code, "US") == 0;
    if (token.equalsIgnoreCase("UK")) return strcmp(code, "GB") == 0;
    return token.equalsIgnoreCase(code) || token.equalsIgnoreCase(stringField(place, "country"));
}
bool regionMatches(const String& token, const cJSON* place) {
    const char* region = stringField(place, "admin1");
    if (token.equalsIgnoreCase(region)) return true;
    if (token.length() != 2 || strcmp(stringField(place, "country_code"), "US") != 0) return false;
    static const char* const states[] = {
        "ALAlabama","AKAlaska","AZArizona","ARArkansas","CACalifornia","COColorado","CTConnecticut",
        "DEDelaware","DCDistrict of Columbia","FLFlorida","GAGeorgia","HIHawaii","IDIdaho","ILIllinois",
        "INIndiana","IAIowa","KSKansas","KYKentucky","LALouisiana","MEMaine","MDMaryland",
        "MAMassachusetts","MIMichigan","MNMinnesota","MSMississippi","MOMissouri","MTMontana",
        "NENebraska","NVNevada","NHNew Hampshire","NJNew Jersey","NMNew Mexico","NYNew York",
        "NCNorth Carolina","NDNorth Dakota","OHOhio","OKOklahoma","OROregon","PAPennsylvania",
        "RIRhode Island","SCSouth Carolina","SDSouth Dakota","TNTennessee","TXTexas","UTUtah",
        "VTVermont","VAVirginia","WAWashington","WVWest Virginia","WIWisconsin","WYWyoming"
    };
    for (const char* state : states)
        if (strncasecmp(token.c_str(), state, 2) == 0 && strcasecmp(state + 2, region) == 0) return true;
    return false;
}
int resolvePlace(const char* query, Place& place) {
    String input(query), parts[3];
    int start = 0;
    unsigned count = 0;
    while (count < 3) {
        int end = input.indexOf(',', start);
        parts[count] = end < 0 ? input.substring(start) : input.substring(start, end);
        parts[count].trim();
        if (parts[count].isEmpty()) return unknownLocation;
        ++count;
        if (end < 0) break;
        if (count == 3) return unknownLocation;
        start = end + 1;
    }
    if (count == 2 && coordinate(parts[0],90,place.lat) && coordinate(parts[1],180,place.lon)) {
        strlcpy(place.name, query, sizeof(place.name));
    } else if (parts[0].equalsIgnoreCase("Riverview") && count >= 2 &&
               (parts[1].equalsIgnoreCase("Florida") || parts[1].equalsIgnoreCase("FL")) &&
               (count == 2 || parts[2].equalsIgnoreCase("USA") || parts[2].equalsIgnoreCase("US") || parts[2].equalsIgnoreCase("United States"))) {
        // Riverview in Hillsborough County, Florida. Bypass a geocoder round trip for the default.
        place.lat = 27.8661; place.lon = -82.3265;
        strlcpy(place.name, "Riverview, FL", sizeof(place.name));
    } else {
        Document doc(nullptr, cJSON_Delete);
        String url = "https://geocoding-api.open-meteo.com/v1/search?count=100&language=en&name=" + encode(parts[0]);
        int result = getJson(url, 65536, doc);
        if (result != 200) return result;
        const cJSON* places = field(doc.get(), "results");
        const cJSON* match = nullptr;
        for (const cJSON* p = places ? places->child : nullptr; p; p = p->next) {
            if (count == 2 && !countryMatches(parts[1], p) && !regionMatches(parts[1], p)) continue;
            if (count == 3 && (!regionMatches(parts[1], p) || !countryMatches(parts[2], p))) continue;
            if (!match) match = p;
            if (parts[0].equalsIgnoreCase(stringField(p, "name"))) {
                match = p;
                break;
            }
        }
        if (!match || !number(match, "latitude",-90,90,place.lat) || !number(match,"longitude",-180,180,place.lon)) return unknownLocation;
        snprintf(place.name, sizeof(place.name), "%s, %s", stringField(match, "name"), stringField(match, "country_code"));
    }
    strlcpy(place.query, query, sizeof(place.query));
    return 200;
}
int fetchWeather(const char* query, Weather& out) {
    static Place cached;
    if (strcmp(query, cached.query) != 0) {
        Place found;
        int result = resolvePlace(query, found);
        if (result != 200) return result;
        cached = found;
    }
    String url = "https://api.open-meteo.com/v1/forecast?latitude=" + String(cached.lat,5) +
                 "&longitude=" + String(cached.lon,5) +
                 "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m&temperature_unit=fahrenheit&wind_speed_unit=mph&timeformat=unixtime";
    Document doc(nullptr,cJSON_Delete);
    int result = getJson(url,4096,doc);
    if (result != 200) return result;
    const cJSON* current = field(doc.get(),"current");
    double temp, humidity, wind, code, asOf;
    if (!number(current,"temperature_2m",-180,170,temp) || !number(current,"relative_humidity_2m",0,100,humidity) ||
        !number(current,"wind_speed_10m",0,500,wind) || !number(current,"weather_code",0,99,code) ||
        !number(current,"time",validEpoch,4102444800.,asOf)) return badData;
    strlcpy(out.place,cached.name,sizeof(out.place));
    out.tempF = temp; out.humidity = int(humidity); out.windMph = wind; out.code = int(code); out.asOf = time_t(asOf);
    return 200;
}

char printable(unsigned long code) {
    if (code >= 32 && code < 127) return char(code);
    if (code == 0x2018 || code == 0x2019 || code == 0x2032) return '\'';
    if (code == 0x201c || code == 0x201d || code == 0x2033) return '"';
    if (code == 0x2013 || code == 0x2014 || code == 0x2212) return '-';
    if (code == 0xe9 || code == 0xe8 || code == 0xea) return 'e';
    if (code == 0xf1) return 'n';
    if (code == 0xf6 || code == 0xf3) return 'o';
    if (code == 0xfc || code == 0xfa) return 'u';
    if (code == 0xe1 || code == 0xe0) return 'a';
    return code <= 32 || code == 160 ? ' ' : '?';
}

// BBC RSS titles contain both CDATA and plain XML. Decode typography for the panel's ASCII font.
void copyTitle(const char* p, const char* end, char (&out)[HeadlineBytes]) {
    while (p < end && isspace((unsigned char)*p)) ++p;
    if (end - p >= 9 && strncmp(p, "<![CDATA[", 9) == 0) {
        p += 9;
        const char* stop = strstr(p, "]]>");
        if (stop && stop <= end) end = stop;
    }
    size_t used = 0;
    while (p < end && used < sizeof(out)-1) {
        unsigned long code = (unsigned char)*p++;
        if (code == '&') {
            const char* stop = static_cast<const char*>(memchr(p, ';', std::min<size_t>(end-p, 12)));
            if (stop) {
                char key[16]{};
                memcpy(key,p,stop-p);
                if (!strcmp(key,"amp")) code = '&';
                else if (!strcmp(key,"apos") || !strcmp(key,"rsquo") || !strcmp(key,"lsquo")) code = '\'';
                else if (!strcmp(key,"quot") || !strcmp(key,"ldquo") || !strcmp(key,"rdquo")) code = '"';
                else if (!strcmp(key,"gt")) code = '>';
                else if (!strcmp(key,"lt")) code = '<';
                else if (!strcmp(key,"nbsp")) code = ' ';
                else if (!strcmp(key,"mdash") || !strcmp(key,"ndash")) code = '-';
                else if (*key == '#') {
                    bool hex = key[1] == 'x' || key[1] == 'X';
                    char* tail;
                    code = strtoul(key + (hex ? 2 : 1), &tail, hex ? 16 : 10);
                    if (*tail) code = '?';
                } else code = '?';
                p = stop + 1;
            }
        } else if (code >= 128) {
            unsigned following = (code & 0xe0) == 0xc0 ? 1 : (code & 0xf0) == 0xe0 ? 2 : (code & 0xf8) == 0xf0 ? 3 : 0;
            code = following ? code & ((1u << (6 - following)) - 1) : '?';
            while (following--) {
                if (p >= end || (static_cast<unsigned char>(*p) & 0xc0) != 0x80) { code = '?'; break; }
                code = (code << 6) | (*p++ & 63);
            }
        }
        char next = printable(code);
        if (next != ' ' || (used && out[used - 1] != ' ')) out[used++] = next;
    }
    if (p < end && used > 4) {
        while (used > sizeof(out)/2 && out[used-1] != ' ') --used;
        used = std::min<size_t>(used, sizeof(out) - 4);
        memcpy(out+used, "...", 3);
        used += 3;
    }
    while (used && out[used-1] == ' ') --used;
    out[used] = 0;
}

int parseNews(const char* cursor, Headlines& out) {
    // Keep the lead story, then favor short broadcaster-written headlines from
    // the next eleven entries. Preserve their feed order and their qualifiers.
    struct Story { const char* start; const char* end; bool brief; bool chosen; };
    Story stories[12]{};
    size_t count = 0;
    char title[HeadlineBytes]{};
    while (count < 12 && (cursor = strstr(cursor,"<item>"))) {
        cursor += 6;
        const char* start = strstr(cursor, "<title>");
        const char* itemEnd = strstr(cursor, "</item>");
        if (!itemEnd) break;
        if (start && start < itemEnd) {
            start += 7;
            const char* end = strstr(start, "</title>");
            if (end && end <= itemEnd) {
                copyTitle(start,end,title);
                if (*title) stories[count++] = {start, end, strlen(title) <= 65, false};
            }
        }
        cursor = itemEnd + 7;
    }
    if (!count) return badData;
    stories[0].chosen = true;
    size_t selected = 1;
    for (bool brief : {true, false}) {
        for (size_t i=1; i<count && selected<6; ++i) {
            if (stories[i].brief != brief) continue;
            stories[i].chosen = true;
            ++selected;
        }
    }
    for (size_t i=0; i<count; ++i)
        if (stories[i].chosen) copyTitle(stories[i].start, stories[i].end, out.titles[out.count++]);
    return 200;
}

int fetchNews(Headlines& out) {
    Body body;
    int result = get("https://feeds.bbci.co.uk/news/world/us_and_canada/rss.xml", 49152, body, true);
    return result == 200 ? parseNews(body.data.get(), out) : result;
}

void feedWorker(void*) {
    int index = weatherIndex;
    uint32_t providerPause[2]{};
    bool paused[2]{};
    vTaskDelay(pdMS_TO_TICKS(500 + esp_random() % 2250));
    for (;;) {
        if (WiFi.status() != WL_CONNECTED || time(nullptr) < validEpoch) {
            vTaskDelay(pdMS_TO_TICKS(800));
            continue;
        }
        char key[81];
        uint32_t now = millis();
        bool due = false;
        for (int tried = 0; tried < jobCount; ++tried) {
            Job& job = jobs[index];
            portENTER_CRITICAL(&lock);
            due = job.enabled && (!job.attempted || int32_t(now - job.due) >= 0);
            if (due) strlcpy(key,job.key,sizeof(key));
            portEXIT_CRITICAL(&lock);
            if (index < weatherIndex) {
                int provider = index >= cryptoBegin;
                if (paused[provider] && int32_t(now - providerPause[provider]) >= 0) paused[provider] = false;
                due = due && !paused[provider];
            }
            if (due) break;
            index = (index + 1) % jobCount;
        }
        if (!due) {
            vTaskDelay(pdMS_TO_TICKS(300));
            continue;
        }
        Quote q;
        Weather w;
        Headlines h;
        const int result = index == weatherIndex ? fetchWeather(key,w) : index == newsIndex ? fetchNews(h) :
                           fetchQuote(index >= cryptoBegin,key,q);
        now = millis();
        const uint32_t retry = result == 429 ? 30 * 60000UL : 3 * 60000UL;
        uint32_t next = now + (result == 200 ? RefreshMs : retry) + esp_random()%10000;
        portENTER_CRITICAL(&lock);
        Job& job = jobs[index];
        if (job.enabled && !strcmp(key,job.key)) {
            job.attempted = true;
            job.due = next;
            job.status.result = result;
            if (result == 200) {
                job.status.received = now;
                if (index == weatherIndex) currentWeather = w;
                else if (index == newsIndex) headlines = h;
                else quotes[index] = q;
            }
        }
        if (index < weatherIndex && result == 429) {
            int provider = index >= cryptoBegin;
            paused[provider] = true;
            providerPause[provider] = next;
            for (int i = provider * TickerCount; i < (provider + 1)*TickerCount; ++i)
                if (jobs[i].enabled) jobs[i].status.result = 429;
        }
        portEXIT_CRITICAL(&lock);
        index = (index + 1) % jobCount;
        vTaskDelay(pdMS_TO_TICKS(1000 + esp_random()%1000));
    }
}

void setJob(int index, bool enabled, const char* key) {
    portENTER_CRITICAL(&lock);
    Job& j = jobs[index];
    if (strcmp(key,j.key) != 0) {
        j = {};
        strlcpy(j.key,key,sizeof(j.key));
        if (index == weatherIndex) currentWeather = {};
        else if (index == newsIndex) headlines = {};
        else quotes[index] = {};
    }
    if (enabled && !j.enabled && j.status.result != 200) j.attempted = false;
    j.enabled = enabled;
    portEXIT_CRITICAL(&lock);
}

bool setTickerRows(int offset, const TickerEntry (&entries)[TickerCount], bool frameEnabled) {
    int route[TickerCount];
    bool used[TickerCount]{};
    // Reserve retained symbols first, including when the user moved them to
    // other rows. Only the display loop writes job keys or the row map.
    for (int row=0; row<TickerCount; ++row) {
        route[row] = -1;
        for (int slot=0; slot<TickerCount; ++slot) {
            if (used[slot] || strcmp(jobs[offset+slot].key, entries[row].symbol) != 0) continue;
            route[row] = slot;
            used[slot] = true;
            break;
        }
    }
    bool any = false;
    int available = 0;
    for (int row=0; row<TickerCount; ++row) {
        if (route[row] < 0) {
            while (used[available]) ++available;
            route[row] = available;
            used[available] = true;
        }
        const auto& entry = entries[row];
        auto& view = quoteRows[offset+row];
        view.job = offset+route[row];
        strlcpy(view.displayName,entry.displayName,sizeof(view.displayName));
        bool enabled = frameEnabled && entry.enabled && entry.symbol[0];
        setJob(view.job,enabled,entry.symbol);
        any |= enabled;
    }
    return any;
}
}

void feeds::configure(const ShowSettings& show, uint16_t mask) {
    // The UI changes far less often than the 1 ms main loop. Never allocate a
    // list or share Arduino Strings between cores to update the worker.
    static uint32_t last = 0;
    static bool first = true;
    if (!first && millis()-last < 150) return;
    first = false;
    last = millis();
    bool market = mask & (1u<<3), crypto = mask & (1u<<6), wx = mask & (1u<<7), news = mask & (1u<<8);
    bool marketWanted = setTickerRows(0,show.marketTickers,market);
    bool cryptoWanted = setTickerRows(cryptoBegin,show.cryptoTickers,crypto);
    bool any = wx || news || marketWanted || cryptoWanted;
    setJob(weatherIndex, wx, show.weatherLocation.c_str());
    setJob(newsIndex, news, "BBC");
    static uint32_t attempt = 0;
    static bool attempted = false;
    if (any && !worker && (!attempted || last-attempt >= 60000)) {
        attempt = last;
        attempted = true;
        xTaskCreate(feedWorker,"vfd-feeds",12288,nullptr,1,&worker);
    }
}

bool feeds::quote(bool crypto, unsigned sequence, TickerEntry& entry, Quote& out, Status& status) {
    int indices[TickerCount], count = 0;
    portENTER_CRITICAL(&lock);
    for (int i=crypto ? cryptoBegin : 0, end=i+TickerCount; i<end; ++i)
        if (jobs[quoteRows[i].job].enabled) indices[count++] = i;
    if (count) {
        const auto& row = quoteRows[indices[sequence % count]];
        strlcpy(entry.displayName,row.displayName,sizeof(entry.displayName));
        strlcpy(entry.symbol,jobs[row.job].key,sizeof(entry.symbol));
        entry.enabled = true;
        out = quotes[row.job];
        status = jobs[row.job].status;
    }
    portEXIT_CRITICAL(&lock);
    return count != 0;
}
void feeds::weather(Weather& out, Status& status) {
    portENTER_CRITICAL(&lock);
    out = currentWeather;
    status = jobs[weatherIndex].status;
    portEXIT_CRITICAL(&lock);
}
bool feeds::headline(unsigned sequence, char (&title)[HeadlineBytes], unsigned& index, unsigned& count, Status& status) {
    portENTER_CRITICAL(&lock);
    status = jobs[newsIndex].status;
    count = headlines.count;
    if (count) {
        index = sequence % count;
        strlcpy(title, headlines.titles[index], sizeof(title));
    }
    portEXIT_CRITICAL(&lock);
    return count != 0;
}
const char* feeds::waiting(const Status& s) {
    if (WiFi.status() != WL_CONNECTED) return "WIFI OFFLINE";
    if (time(nullptr) < validEpoch) return "WAITING FOR TIME";
    if (!worker) return "WAITING FOR MEMORY";
    if (s.result == 429) return "RATE LIMITED";
    if (s.result == unknownLocation) return "LOCATION NOT FOUND";
    if (s.result == unknownSymbol) return "SYMBOL UNAVAILABLE";
    if (s.result != 0) return "FEED UNAVAILABLE";
    return "FETCHING DATA";
}
bool feeds::stale(const Status& s) {
    return WiFi.status() != WL_CONNECTED || s.result != 200 || millis()-s.received > 2*RefreshMs;
}

