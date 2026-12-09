#pragma once

#include <stddef.h>
#include <stdint.h>
#include <time.h>

struct ShowSettings;
struct TickerEntry;

namespace feeds {
constexpr size_t HistoryCount = 100;
constexpr uint32_t RefreshMs = 15 * 60000UL;
struct Quote {
    float close[HistoryCount]{};
    uint8_t count = 0;
    float price = 0;
    time_t asOf = 0;
    char units[12]{};
};
struct Weather {
    char place[64]{};
    float tempF = 0, windMph = 0;
    int humidity = 0, code = 0;
    time_t asOf = 0;
};
constexpr size_t HeadlineBytes = 176;
struct Headlines {
    char titles[6][HeadlineBytes]{};
    uint8_t count = 0;
};
struct Status {
    int result = 0; // 0 waiting, HTTP code, or a negative local error.
    uint32_t received = 0;
};
void configure(const ShowSettings& show, uint16_t mask);
bool quote(bool crypto, unsigned sequence, TickerEntry& entry, Quote& out, Status& status);
void weather(Weather& out, Status& status);
bool headline(unsigned sequence, char (&title)[HeadlineBytes], unsigned& index, unsigned& count, Status& status);
const char* waiting(const Status& status);
bool stale(const Status& status);
}
