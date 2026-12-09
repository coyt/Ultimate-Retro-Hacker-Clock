#include "settings.h"

#include <nvs.h>
#include <esp_err.h>
#include <cmath>
#include <cstring>
#include <memory>
#include <new>

namespace {
constexpr size_t maxLegacyBytes = 4000; // ESP-IDF's NVS string limit, including NUL.
constexpr char ns[] = "large-vfd-v2";
constexpr char legacyKey[] = "config";
constexpr char blobKey[] = "config2";
constexpr unsigned currentSchema = 4;
constexpr uint32_t maxInterval = 7 * 24 * 3600;
constexpr uint32_t maxDuration = 24 * 3600;
using Tree = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;
using Printed = std::unique_ptr<char, decltype(&cJSON_free)>;

bool fail(String& error, const char* message) {
    error = message;
    return false;
}

bool fieldError(String& error, const char* field, const char* message) {
    error = String(field) + " " + message;
    return false;
}

const cJSON* get(const cJSON* node, const char* field) {
    return cJSON_GetObjectItemCaseSensitive(node, field);
}

template<size_t N>
bool objectKeys(const cJSON* node, const char* const (&allowed)[N], String& error) {
    if (!cJSON_IsObject(node)) return fail(error, "Expected a JSON object");
    for (auto* item = node->child; item; item = item->next) {
        bool known = false;
        for (auto* name : allowed) {
            if (!strcmp(item->string, name)) { known = true; break; }
        }
        if (!known) return fieldError(error, item->string, "is an unknown field");
        if (get(node, item->string) != item)
            return fieldError(error, item->string, "appears more than once");
    }
    return true;
}

bool number(const cJSON* item, uint32_t low, uint32_t high, uint32_t& out) {
    if (!cJSON_IsNumber(item)) return false;
    double value = item->valuedouble;
    if (!std::isfinite(value) || value < low || value > high || value != std::floor(value)) return false;
    out = static_cast<uint32_t>(value);
    return true;
}

bool integerField(const cJSON* node, const char* name, uint32_t low, uint32_t high,
                  uint32_t& out, String& error) {
    return number(get(node, name), low, high, out) || fieldError(error, name, "outside allowed integer range");
}

bool boolField(const cJSON* node, const char* name, bool& out, String& error) {
    const cJSON* value = get(node, name);
    if (!cJSON_IsBool(value)) return fieldError(error, name, "must be true or false");
    out = cJSON_IsTrue(value);
    return true;
}

bool stringValue(const cJSON* item, size_t limit, String& out, const char* name, String& error) {
    if (!cJSON_IsString(item) || !item->valuestring || strlen(item->valuestring) > limit)
        return fieldError(error, name, "is missing, too long or is not a string");
    out = item->valuestring;
    return out.length() == strlen(item->valuestring) || fail(error, "Insufficient memory");
}

bool digit(char c) { return c >= '0' && c <= '9'; }
bool letter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool hexDigit(char c) { return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

// POSIX TZ grammar used by ESP libc: EST5, UTC0, EST5EDT,M3.2.0/2,M11.1.0/2.
bool boundedDigits(const char*& p, int min, int max) {
    if (!digit(*p)) return false;
    int n = 0;
    do {
        n = n * 10 + *p++ - '0';
        if (n > max) return false;
    } while (digit(*p));
    return n >= min;
}

bool tzName(const char*& p) {
    bool quoted = *p == '<';
    if (quoted) ++p;
    const char* start = p;
    while (letter(*p) || (quoted && (digit(*p) || *p == '+' || *p == '-'))) ++p;
    if (p - start < 3) return false;
    if (quoted && *p++ != '>') return false;
    return true;
}

bool tzOffset(const char*& p, int hourLimit) {
    if (*p == '+' || *p == '-') ++p;
    if (!boundedDigits(p, 0, hourLimit)) return false;
    for (int i = 0; i < 2 && *p == ':'; ++i) {
        ++p;
        if (!boundedDigits(p, 0, 59)) return false;
    }
    return true;
}

bool transition(const char*& p) {
    if (*p == 'M') {
        ++p;
        if (!boundedDigits(p, 1, 12) || *p++ != '.' || !boundedDigits(p, 1, 5) ||
            *p++ != '.' || !boundedDigits(p, 0, 6)) return false;
    } else if (*p == 'J') {
        ++p;
        if (!boundedDigits(p, 1, 365)) return false;
    } else if (!boundedDigits(p, 0, 365)) return false;
    if (*p != '/') return true;
    ++p;
    return tzOffset(p, 167);
}

bool validTimezone(const String& timezone) {
    const char* p = timezone.c_str();
    if (!tzName(p) || !tzOffset(p, 24)) return false;
    if (!*p) return true;
    if (!tzName(p)) return false;
    if (*p && *p != ',' && !tzOffset(p, 24)) return false;
    if (!*p) return true;
    return *p++ == ',' && transition(p) && *p++ == ',' && transition(p) && !*p;
}

bool peerIp(const String& value) {
    if (!value.length()) return true;
    const char* p = value.c_str();
    for (int i = 0; i < 4; ++i) {
        const char* start = p;
        if (!boundedDigits(p, 0, 255) || (p - start > 1 && *start == '0')) return false;
        if (i == 0) {
            const int first = atoi(start);
            if (first == 0 || first == 127 || first >= 224) return false;
        }
        if (i < 3 && *p++ != '.') return false;
    }
    return *p == '\0';
}

bool galleryOrigin(const cJSON* item, String& output, String& error) {
    String raw;
    if (!stringValue(item,97,raw,"galleryUrl",error)) return false;
    if (raw.length() == 0) { output = ""; return true; }
    char url[98];
    strcpy(url,raw.c_str());
    size_t size = raw.length();
    if (url[size-1] == '/') url[--size] = 0;
    if (size > 96) return fail(error,"Gallery origin is too long");
    const char* p = url;
    if (!strncmp(p,"http://",7)) p += 7;
    else if (!strncmp(p,"https://",8)) p += 8;
    else return fail(error,"Expected an HTTP or HTTPS gallery origin");
    const char* host = p;
    bool numeric = true;
    do {
        const char* label = p;
        while (letter(*p) || digit(*p) || *p == '-') {
            if (!digit(*p)) numeric = false;
            ++p;
        }
        if (label == p || p-label > 63 || *label == '-' || p[-1] == '-')
            return fail(error,"Invalid gallery host name");
        if (*p != '.') break;
        ++p;
    } while (true);
    if (numeric) {
        char address[16] = {};
        const size_t len = static_cast<size_t>(p - host);
        if (len >= sizeof(address)) return fail(error,"Invalid gallery IPv4 address");
        memcpy(address,host,len);
        if (!peerIp(String(address))) return fail(error,"Invalid gallery IPv4 address");
    }
    if (*p == ':') {
        ++p;
        if (!boundedDigits(p,1,65535)) return fail(error,"Invalid gallery port");
    }
    if (*p) return fail(error,"Gallery origin must contain only a scheme, host and optional port");
    output = url;
    return output.length() == size || fail(error,"Insufficient memory");
}

bool validWifiKey(const String& value) {
    const size_t length = value.length();
    if (length == 0 || (length >= 8 && length <= 63)) return true;
    if (length != 64) return false;
    for (size_t i = 0; i < length; ++i) if (!hexDigit(value[i])) return false;
    return true;
}

// cJSON represents strings as NUL-terminated C strings. Reject embedded NULs
// before parsing so a malicious or accidental suffix cannot be silently lost.
bool decodeText(const char* s, size_t length, Tree& root, String& error) {
    if (!s) return fail(error, "Null JSON buffer");
    if (!length || length > ConfigJsonMaxBytes) return fail(error, "JSON is empty or too large");
    if (memchr(s, 0, length) != nullptr) return fail(error, "Embedded NUL is invalid");
    bool inString = false;
    int depth = 0;
    for (size_t i = 0; i < length; ++i) {
        if (s[i] == '"') inString = !inString;
        else if (inString && s[i] == '\\') {
            ++i;
            if (i + 4 < length && !strncmp(s+i, "u0000", 5)) return fail(error, "Embedded NUL is invalid");
        } else if (inString && static_cast<unsigned char>(s[i]) < 32)
            return fail(error, "Unescaped control character in string");
        else if (!inString && (s[i] == '{' || s[i] == '[')) {
            if (++depth > 12) return fail(error, "JSON nesting limit exceeded");
        } else if (!inString && (s[i] == '}' || s[i] == ']')) {
            if (--depth < 0) return fail(error, "Unbalanced JSON");
        }
    }
    const char* end = nullptr;
    root.reset(cJSON_ParseWithLengthOpts(s, length, &end, false));
    if (root) {
        while (end < s + length && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')) ++end;
        if (end != s + length) return fail(error, "Trailing content after JSON");
    }
    return root != nullptr || fail(error, "Invalid JSON");
}

bool readTiming(const cJSON* item, DemoTiming& t, String& error) {
    static const char* const keys[] = {"randomInterval","randomDuration","intervalSec","intervalMinSec",
                                      "intervalMaxSec","durationSec","durationMinSec","durationMaxSec"};
    if (!objectKeys(item, keys, error) ||
        !boolField(item,"randomInterval", t.randomInterval, error) ||
        !boolField(item,"randomDuration", t.randomDuration, error) ||
        !integerField(item,"intervalSec",1,maxInterval,t.intervalSec,error) ||
        !integerField(item,"intervalMinSec",1,maxInterval,t.intervalMinSec,error) ||
        !integerField(item,"intervalMaxSec",1,maxInterval,t.intervalMaxSec,error) ||
        !integerField(item,"durationSec",1,maxDuration,t.durationSec,error) ||
        !integerField(item,"durationMinSec",1,maxDuration,t.durationMinSec,error) ||
        !integerField(item,"durationMaxSec",1,maxDuration,t.durationMaxSec,error)) return false;
    if (t.intervalMinSec > t.intervalMaxSec || t.durationMinSec > t.durationMaxSec)
        return fail(error, "A demo minimum exceeds its maximum");
    return true;
}

bool appendTiming(cJSON* array, const DemoTiming& t) {
    Tree item(cJSON_CreateObject(),cJSON_Delete);
    if (!item ||
        !cJSON_AddBoolToObject(item.get(),"randomInterval",t.randomInterval) ||
        !cJSON_AddBoolToObject(item.get(),"randomDuration",t.randomDuration) ||
        !cJSON_AddNumberToObject(item.get(),"intervalSec",t.intervalSec) ||
        !cJSON_AddNumberToObject(item.get(),"intervalMinSec",t.intervalMinSec) ||
        !cJSON_AddNumberToObject(item.get(),"intervalMaxSec",t.intervalMaxSec) ||
        !cJSON_AddNumberToObject(item.get(),"durationSec",t.durationSec) ||
        !cJSON_AddNumberToObject(item.get(),"durationMinSec",t.durationMinSec) ||
        !cJSON_AddNumberToObject(item.get(),"durationMaxSec",t.durationMaxSec) ||
        !cJSON_AddItemToArray(array,item.get())) return false;
    item.release();
    return true;
}

bool appendItem(cJSON* parent, const char* name, cJSON* item) {
    Tree child(item,cJSON_Delete);
    if (!child) return false;
    if (name ? !cJSON_AddItemToObject(parent,name,item) : !cJSON_AddItemToArray(parent,item)) return false;
    child.release();
    return true;
}

bool appendTickers(cJSON* root, const char* name, const TickerEntry (&entries)[TickerCount]) {
    cJSON* array = cJSON_AddArrayToObject(root, name);
    if (!array) return false;
    for (const auto& entry : entries) {
        Tree row(cJSON_CreateObject(), cJSON_Delete);
        if (!row || !cJSON_AddStringToObject(row.get(), "symbol", entry.symbol) ||
            !cJSON_AddBoolToObject(row.get(), "enabled", entry.enabled) ||
            !cJSON_AddStringToObject(row.get(), "displayName", entry.displayName) ||
            !cJSON_AddItemToArray(array, row.get())) return false;
        row.release();
    }
    return true;
}

bool readTickers(const cJSON* array, bool market, TickerEntry (&out)[TickerCount], String& error) {
    if (!cJSON_IsArray(array) || cJSON_GetArraySize(array) != TickerCount)
        return fail(error, "Expected ten ticker rows");
    static const char* const keys[] = {"symbol", "enabled", "displayName"};
    for (int i = 0; i < TickerCount; ++i) {
        const cJSON* row = cJSON_GetArrayItem(array, i);
        if (!objectKeys(row, keys, error) || !boolField(row, "enabled", out[i].enabled, error)) return false;
        const cJSON* symbol = get(row, "symbol");
        if (!cJSON_IsString(symbol) || !symbol->valuestring || strlen(symbol->valuestring) >= sizeof(out[i].symbol))
            return fail(error, "Ticker symbols are limited to 16 characters");
        if (out[i].enabled && !symbol->valuestring[0]) return fail(error, "An enabled ticker needs a symbol");
        size_t n = 0;
        for (const char* p = symbol->valuestring; *p; ++p) {
            char c = *p;
            if (!(letter(c) || digit(c) || (market && strchr("^.-=", c))))
                return fail(error, market ? "Invalid market symbol" : "Invalid crypto symbol");
            out[i].symbol[n++] = c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
        }
        out[i].symbol[n] = '\0';
        out[i].displayName[0] = '\0';
        if (const auto* name = get(row, "displayName")) {
            if (!cJSON_IsString(name) || !name->valuestring || strlen(name->valuestring) > TickerDisplayNameMax)
                return fail(error, "Ticker display names are limited to 24 characters");
            for (const char* p = name->valuestring; *p; ++p)
                if (static_cast<unsigned char>(*p) < 32 || static_cast<unsigned char>(*p) > 126)
                    return fail(error, "Ticker display names must use printable ASCII");
            strcpy(out[i].displayName, name->valuestring);
        }
    }
    return true;
}

// The 20 KiB NVS partition also holds Wi-Fi data, the original 2.0 record
// and the previous blob during each atomic replacement. Store repeated JSON
// keys once as a table header, e.g. [["symbol","enabled","displayName"],["BTC",true,"Bitcoin"],...].
// The API and protocol continue using ordinary named objects for every row.
bool storageTable(cJSON* show, const char* name, int rows, int columns, bool pack) {
    cJSON* input = cJSON_GetObjectItemCaseSensitive(show, name);
    if (!cJSON_IsArray(input) || cJSON_GetArraySize(input) != rows + (pack ? 0 : 1)) return false;
    cJSON* first = cJSON_GetArrayItem(input, 0);
    if ((pack ? !cJSON_IsObject(first) : !cJSON_IsArray(first)) || cJSON_GetArraySize(first) != columns) return false;
    Tree output(cJSON_CreateArray(), cJSON_Delete);
    if (!output) return false;
    const char* names[8]{};
    if (columns > 8) return false;
    int column = 0;
    for (auto* cell = first->child; cell; cell = cell->next) {
        if (!pack && !cJSON_IsString(cell)) return false;
        names[column++] = pack ? cell->string : cell->valuestring;
    }
    if (pack) {
        cJSON* header = cJSON_CreateArray();
        if (!appendItem(output.get(), nullptr, header)) return false;
        for (int j = 0; j < columns; ++j)
            if (!appendItem(header, nullptr, cJSON_CreateString(names[j]))) return false;
    }
    for (int i = 0; i < rows; ++i) {
        cJSON* source = cJSON_GetArrayItem(input, i + (pack ? 0 : 1));
        if ((pack ? !cJSON_IsObject(source) : !cJSON_IsArray(source)) || cJSON_GetArraySize(source) != columns) return false;
        cJSON* row = pack ? cJSON_CreateArray() : cJSON_CreateObject();
        if (!appendItem(output.get(), nullptr, row)) return false;
        for (int j = 0; j < columns; ++j) {
            const cJSON* cell = pack ? get(source, names[j]) : cJSON_GetArrayItem(source, j);
            if (!cell || !appendItem(row, pack ? nullptr : names[j], cJSON_Duplicate(cell, false))) return false;
        }
    }
    if (!cJSON_ReplaceItemInObjectCaseSensitive(show, name, output.get())) return false;
    output.release();
    return true;
}

bool storageShow(cJSON* show, bool pack, unsigned schema) {
    const int demos = schema == 2 ? 8 : (schema == 3 ? 9 : DemoCount);
    const int tickerColumns = schema == 2 ? 2 : 3;
    return storageTable(show, "demos", demos, 8, pack) &&
           storageTable(show, "marketTickers", TickerCount, tickerColumns, pack) &&
           storageTable(show, "cryptoTickers", TickerCount, tickerColumns, pack);
}

bool decodeUnit(const cJSON* root, UnitSettings& next, bool storage, String& error) {
    static const char* const uiKeys[] = {"role","ssid","password","otaPassword","masterIp","slaveIps","show"};
    static const char* const storeKeys[] = {"schema","role","ssid","password","otaPassword","masterIp","slaveIps",
                                            "show","slot","assignedShow"};
    if (!(storage ? objectKeys(root,storeKeys,error) : objectKeys(root,uiKeys,error))) return false;
    if (storage) {
        uint32_t schema;
        if (!integerField(root,"schema",1,currentSchema,schema,error)) return false;
        for (auto* field : uiKeys) if (!get(root,field)) return fieldError(error,field,"missing from storage");
    }

    const Role oldRole = next.role;
    const String oldMaster = next.masterIp;
    if (const auto* item = get(root,"role")) {
        if (!cJSON_IsString(item)) return fail(error,"Invalid role");
        if (!strcmp(item->valuestring,"standalone")) next.role = Role::Standalone;
        else if (!strcmp(item->valuestring,"master")) next.role = Role::Master;
        else if (!strcmp(item->valuestring,"slave")) next.role = Role::Slave;
        else return fail(error,"Invalid role");
    }
    if (const auto* item = get(root,"ssid"))
        if (!stringValue(item,32,next.ssid,"ssid",error)) return false;
    if (const auto* item = get(root,"password")) {
        if (!stringValue(item,64,next.password,"password",error)) return false;
        if (!validWifiKey(next.password)) return fail(error,"Wi-Fi password must be empty, 8-63 bytes, or 64 hex digits");
    }
    if (const auto* item = get(root,"otaPassword")) {
        if (!stringValue(item,64,next.otaPassword,"otaPassword",error)) return false;
        if (next.otaPassword.length() && next.otaPassword.length() < 8)
            return fail(error,"OTA password must be empty or 8-64 bytes");
    }
    if (const auto* item = get(root,"masterIp")) {
        if (!stringValue(item,15,next.masterIp,"masterIp",error)) return false;
        if (!peerIp(next.masterIp)) return fail(error,"Invalid master IPv4 address");
    }
    if (const auto* arr = get(root,"slaveIps")) {
        if (!cJSON_IsArray(arr) || cJSON_GetArraySize(arr) != 5) return fail(error,"Expected five slave IP entries");
        for (int i=0; i<5; ++i) {
            if (!stringValue(cJSON_GetArrayItem(arr,i),15,next.slaveIps[i],"slaveIps",error)) return false;
            if (!peerIp(next.slaveIps[i])) return fail(error,"Invalid slave IPv4 address");
            if (next.slaveIps[i].length())
                for (int j=0; j<i; ++j) if (next.slaveIps[i] == next.slaveIps[j])
                    return fail(error,"Two positions use the same slave IP");
        }
    }
    if (const auto* show = get(root,"show"))
        if (!showFromJson(show,next.show,error)) return false;
    if (storage) {
        uint32_t slot;
        if (!integerField(root,"slot",0,6,slot,error)) return false;
        if (slot && (slot < 2 || next.role != Role::Slave || !next.masterIp.length()))
            return fail(error,"Invalid stored slot assignment");
        next.slot = static_cast<uint8_t>(slot);
        if (slot && !showFromJson(get(root,"assignedShow"),next.assignedShow,error)) return false;
    } else if (oldRole != next.role || oldMaster != next.masterIp) {
        next.slot = 0;
        next.assignedShow = ShowSettings{};
    }
    return true;
}

String encodeUnit(const UnitSettings& s, bool storage) {
    Tree root(cJSON_CreateObject(), cJSON_Delete);
    if (!root ||
        !cJSON_AddStringToObject(root.get(),"role",roleName(s.role)) ||
        !cJSON_AddStringToObject(root.get(),"ssid",s.ssid.c_str()) ||
        !cJSON_AddStringToObject(root.get(),"masterIp",s.masterIp.c_str()) ||
        !cJSON_AddNumberToObject(root.get(),"slot",s.slot)) return {};
    auto* ips = cJSON_AddArrayToObject(root.get(),"slaveIps");
    if (!ips) return {};
    for (const auto& ip : s.slaveIps)
        if (!appendItem(ips,nullptr,cJSON_CreateString(ip.c_str()))) return {};
    if (!appendItem(root.get(),"show", showToJson(s.show))) return {};
    if (storage) {
        if (!storageShow(cJSON_GetObjectItemCaseSensitive(root.get(),"show"), true, currentSchema)) return {};
        if (!cJSON_AddNumberToObject(root.get(),"schema",currentSchema) ||
            !cJSON_AddStringToObject(root.get(),"password",s.password.c_str()) ||
            !cJSON_AddStringToObject(root.get(),"otaPassword",s.otaPassword.c_str())) return {};
        if (s.slot && (!appendItem(root.get(),"assignedShow",showToJson(s.assignedShow)) ||
                       !storageShow(cJSON_GetObjectItemCaseSensitive(root.get(),"assignedShow"), true, currentSchema))) return {};
    } else if (!cJSON_AddBoolToObject(root.get(),"hasPassword",s.password.length() != 0) ||
               !cJSON_AddBoolToObject(root.get(),"hasOtaPassword",s.otaPassword.length() != 0)) return {};
    Printed buffer(cJSON_PrintUnformatted(root.get()), cJSON_free);
    return buffer ? String(buffer.get()) : String();
}

struct Nvs {
    nvs_handle_t handle = 0;
    ~Nvs() { if (handle) nvs_close(handle); }
};

bool nvsError(esp_err_t code, String& error) {
    error = String("Configuration storage: ") + esp_err_to_name(code);
    return false;
}

esp_err_t readStored(nvs_handle_t handle, String& value) {
    size_t size = 0;
    esp_err_t r = nvs_get_blob(handle,blobKey,nullptr,&size);
    const bool legacy = r == ESP_ERR_NVS_NOT_FOUND;
    if (legacy) r = nvs_get_str(handle,legacyKey,nullptr,&size);
    if (r != ESP_OK) return r;
    if (!size || size > (legacy ? maxLegacyBytes : ConfigJsonMaxBytes + 1)) return ESP_ERR_NVS_INVALID_LENGTH;
    std::unique_ptr<char[]> buffer(new (std::nothrow) char[size]);
    if (!buffer) return ESP_ERR_NO_MEM;
    r = legacy ? nvs_get_str(handle,legacyKey,buffer.get(),&size) : nvs_get_blob(handle,blobKey,buffer.get(),&size);
    if (r != ESP_OK) return r;
    if (buffer[size - 1] != '\0' || memchr(buffer.get(), 0, size - 1)) return ESP_ERR_NVS_INVALID_LENGTH;
    value = buffer.get();
    return value.length()+1 == size ? ESP_OK : ESP_ERR_NO_MEM;
}

// Upgraded panels can retain both the old 2.0 string and an active
// 2.1+ blob. A new blob and its previous generation must coexist during an
// atomic write. Reclaim only that obsolete string and only under pressure,
// after validating the blob that will survive an interrupted migration.
bool reclaimLegacyBackup(nvs_handle_t handle) {
    size_t size = 0;
    if (nvs_get_str(handle, legacyKey, nullptr, &size) != ESP_OK ||
        nvs_get_blob(handle, blobKey, nullptr, &size) != ESP_OK) return false;
    std::unique_ptr<UnitSettings> previous(new (std::nothrow) UnitSettings);
    String error;
    if (!previous || !loadSettings(*previous, error)) return false;
    return nvs_erase_key(handle, legacyKey) == ESP_OK && nvs_commit(handle) == ESP_OK;
}
} // namespace

cJSON* parseBoundedJson(const char* text, size_t length, String& error) {
    error = "";
    Tree root(nullptr,cJSON_Delete);
    return decodeText(text,length,root,error) ? root.release() : nullptr;
}

const char* roleName(Role role) {
    switch (role) {
        case Role::Master: return "master";
        case Role::Slave: return "slave";
        default: return "standalone";
    }
}

cJSON* showToJson(const ShowSettings& s) {
    Tree root(cJSON_CreateObject(),cJSON_Delete);
    if (!root || !cJSON_AddStringToObject(root.get(),"timezone",s.timezone.c_str()) ||
        !cJSON_AddStringToObject(root.get(),"galleryUrl",s.galleryUrl.c_str()) ||
        !cJSON_AddStringToObject(root.get(),"weatherLocation",s.weatherLocation.c_str()) ||
        !cJSON_AddBoolToObject(root.get(),"hour12",s.hour12) ||
        !cJSON_AddNumberToObject(root.get(),"forceFrame",s.forceFrame) ||
        !appendTickers(root.get(),"marketTickers",s.marketTickers) ||
        !appendTickers(root.get(),"cryptoTickers",s.cryptoTickers) ||
        !cJSON_AddNumberToObject(root.get(),"font",s.font) ||
        !cJSON_AddBoolToObject(root.get(),"slaveNtp",s.slaveNtp) ||
        !cJSON_AddNumberToObject(root.get(),"minDurationSec",s.minDurationSec) ||
        !cJSON_AddNumberToObject(root.get(),"maxDurationSec",s.maxDurationSec)) return nullptr;
    auto* masks = cJSON_AddArrayToObject(root.get(),"masks");
    auto* demos = cJSON_AddArrayToObject(root.get(),"demos");
    if (!masks || !demos) return nullptr;
    for (uint16_t mask : s.masks)
        if (!appendItem(masks,nullptr,cJSON_CreateNumber(mask))) return nullptr;
    for (const auto& demo : s.demos)
        if (!appendTiming(demos,demo)) return nullptr;
    return root.release();
}

bool showFromJson(const cJSON* root, ShowSettings& out, String& error) {
    error = "";
    static const char* const legacyKeys[] = {"timezone","galleryUrl","font","slaveNtp","masks","minDurationSec","maxDurationSec","demos"};
    static const char* const keys[] = {"timezone","galleryUrl","font","slaveNtp","masks","minDurationSec","maxDurationSec","demos",
                                       "weatherLocation","hour12","forceFrame","marketTickers","cryptoTickers"};
    const auto* demos = get(root,"demos");
    const int count = cJSON_GetArraySize(demos);
    const bool legacy = count == 5;
    if (!cJSON_IsArray(demos) || (!legacy && count != 8 && count != 9 && count != DemoCount))
        return fail(error,"Unsupported number of demo schedules");
    ShowSettings next;
    uint32_t font;
    if (!(legacy ? objectKeys(root,legacyKeys,error) : objectKeys(root,keys,error)) ||
        !stringValue(get(root,"timezone"),96,next.timezone,"timezone",error) ||
        !integerField(root,"font",0,legacy ? 7 : 11,font,error) ||
        !boolField(root,"slaveNtp",next.slaveNtp,error) ||
        !integerField(root,"minDurationSec",1,maxDuration,next.minDurationSec,error) ||
        !integerField(root,"maxDurationSec",1,maxDuration,next.maxDurationSec,error)) return false;
    if (const auto* origin = get(root,"galleryUrl"))
        if (!galleryOrigin(origin,next.galleryUrl,error)) return false;
    if (legacy && next.galleryUrl == "https://immanencepure.xyz") next.galleryUrl = "";
    if (!legacy) {
        if (!boolField(root,"hour12",next.hour12,error) ||
            !stringValue(get(root,"weatherLocation"),80,next.weatherLocation,"weatherLocation",error) ||
            !readTickers(get(root,"marketTickers"),true,next.marketTickers,error) ||
            !readTickers(get(root,"cryptoTickers"),false,next.cryptoTickers,error)) return false;
        bool place = false;
        for (size_t i = 0; i < next.weatherLocation.length(); ++i) {
            const auto c = static_cast<unsigned char>(next.weatherLocation[i]);
            if (c < 32 || c == 127) return fail(error,"Weather location contains a control character");
            if (c != ' ') place = true;
        }
        if (!place) return fail(error,"Enter a weather location");
        const cJSON* forced = get(root,"forceFrame");
        if (cJSON_IsNumber(forced) && forced->valuedouble == -1) next.forceFrame = -1;
        else {
            uint32_t id;
            if (!number(forced, 0, count, id)) return fail(error,"Invalid frame override");
            next.forceFrame = static_cast<int8_t>(id);
        }
    }
    next.font = static_cast<uint8_t>(font);
    if (!validTimezone(next.timezone)) return fail(error,"Expected a POSIX timezone, e.g. UTC0 or EST5EDT,M3.2.0/2,M11.1.0/2");
    if (next.minDurationSec > next.maxDurationSec) return fail(error,"Global minimum exceeds global maximum");
    const auto* masks = get(root,"masks");
    if (!cJSON_IsArray(masks) || cJSON_GetArraySize(masks)!=6) return fail(error,"Expected six display masks");
    for (int i=0; i<6; ++i) {
        uint32_t mask;
        if (!number(cJSON_GetArrayItem(masks,i),0,(1U << (count+1))-1,mask)) return fail(error,"Invalid display mask");
        if (legacy && (mask & (1u << 3))) mask |= 1u << 6; // The old ticker displayed both asset classes.
        next.masks[i] = static_cast<uint16_t>(mask);
    }
    for (int i=0; i<count; ++i)
        if (!readTiming(cJSON_GetArrayItem(demos,i),next.demos[i],error)) return false;
    if (legacy) next.demos[6-1] = next.demos[3-1];
    out = next;
    return true;
}

String configJson(const UnitSettings& s) { return encodeUnit(s,false); }

bool applyConfigJson(const String& json, UnitSettings& settings, String& error) {
    error = "";
    Tree root(nullptr,cJSON_Delete);
    if (!decodeText(json.c_str(),json.length(),root,error)) return false;
    UnitSettings candidate = settings;
    if (!decodeUnit(root.get(),candidate,false,error)) return false;
    settings = candidate;
    return true;
}

bool loadSettings(UnitSettings& settings, String& error) {
    error = "";
    settings = UnitSettings{};
    Nvs file;
    auto r = nvs_open(ns,NVS_READONLY,&file.handle);
    if (r == ESP_ERR_NVS_NOT_FOUND) return true;
    if (r != ESP_OK) return nvsError(r,error);
    String json;
    r = readStored(file.handle,json);
    if (r == ESP_ERR_NVS_NOT_FOUND) return true;
    if (r != ESP_OK) return nvsError(r,error);
    Tree root(nullptr,cJSON_Delete);
    UnitSettings next;
    if (!decodeText(json.c_str(),json.length(),root,error)) return false;
    const auto* schema = get(root.get(), "schema");
    uint32_t storedSchema;
    if (number(schema, 2, currentSchema, storedSchema)) {
        auto* show = cJSON_GetObjectItemCaseSensitive(root.get(), "show");
        auto* assigned = cJSON_GetObjectItemCaseSensitive(root.get(), "assignedShow");
        if (!storageShow(show, false, storedSchema) || (assigned && !storageShow(assigned, false, storedSchema)))
            return fail(error, "Invalid configuration table or insufficient memory");
    }
    if (!decodeUnit(root.get(),next,true,error)) return false;
    settings = next;
    return true;
}

bool saveSettings(const UnitSettings& settings, String& error) {
    error = "";
    String json = encodeUnit(settings,true);
    if (!json.length() || json.length() > ConfigJsonMaxBytes)
        return fail(error,"Configuration exceeds available storage or memory");
    Nvs file;
    auto r = nvs_open(ns,NVS_READWRITE,&file.handle);
    if (r != ESP_OK) return nvsError(r,error);
    String previous;
    r = readStored(file.handle,previous);
    if (r == ESP_OK && json == previous) return true;
    if (r != ESP_OK && r != ESP_ERR_NVS_NOT_FOUND) return nvsError(r,error);
    r = nvs_set_blob(file.handle,blobKey,json.c_str(),json.length()+1);
    if (r == ESP_ERR_NVS_NOT_ENOUGH_SPACE && reclaimLegacyBackup(file.handle))
        r = nvs_set_blob(file.handle,blobKey,json.c_str(),json.length()+1);
    if (r == ESP_OK) r = nvs_commit(file.handle);
    return r == ESP_OK || nvsError(r,error);
}



