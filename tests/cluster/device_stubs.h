#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

struct String : std::string {
    using std::string::string;
    using std::string::operator=;
    String(const std::string& text) : std::string(text) {}
    bool isEmpty() const { return empty(); }
};

using esp_err_t = int;
using nvs_handle_t = unsigned;
enum nvs_open_mode_t { NVS_READONLY, NVS_READWRITE };
enum { ESP_OK, ESP_ERR_NVS_NOT_FOUND, ESP_ERR_NVS_INVALID_LENGTH, ESP_ERR_NO_MEM, ESP_ERR_NVS_NOT_ENOUGH_SPACE };
inline const char* esp_err_to_name(int) { return "simulated NVS failure"; }

esp_err_t nvs_open(const char*, nvs_open_mode_t, nvs_handle_t*);
esp_err_t nvs_get_str(nvs_handle_t, const char*, char*, size_t*);
esp_err_t nvs_get_blob(nvs_handle_t, const char*, void*, size_t*);
esp_err_t nvs_set_blob(nvs_handle_t, const char*, const void*, size_t);
esp_err_t nvs_erase_key(nvs_handle_t, const char*);
esp_err_t nvs_commit(nvs_handle_t);
void nvs_close(nvs_handle_t);
