#include "content.h"
#include "feeds.h"
#include "panel.h"
#include "settings.h"
#include "media/live_gallery.h"
#include "media/sketch_gallery.h"

#include <Arduino.h>
#include <cmath>
#include <esp_random.h>

#if __has_include("media/gallery_frames.h")
#include "media/gallery_frames.h"
#define VFD_IMPORTED_GALLERY
#endif

namespace {
using feeds::Quote;
bool localGallery = true;

void chart(const Quote& quote) {
    constexpr int left = 7, right = 120, top = 125, bottom = 204;
    panel::rect(left - 2, top - 2, right - left + 5, bottom - top + 5);
    for (int x = left; x <= right; x += 5) panel::pixel(x, (top + bottom) / 2);
    if (quote.count < 2) {
        panel::centered(154, "HISTORY PENDING");
        return;
    }
    float low = quote.close[0], high = low;
    for (uint8_t i = 1; i < quote.count; ++i) {
        low = fminf(low, quote.close[i]);
        high = fmaxf(high, quote.close[i]);
    }
    int lastX = left, lastY = 0;
    for (uint8_t i = 0; i < quote.count; ++i) {
        const int x = left + (right - left) * i / (quote.count - 1);
        const int y = high == low ? (top + bottom) / 2 :
            bottom - lroundf((quote.close[i] - low) * (bottom - top) / (high - low));
        if (i > 0) panel::line(lastX, lastY, x, y);
        lastX = x;
        lastY = y;
    }
}


const char* conditions(int code) {
    switch (code) {
    case 0: return "Clear sky";
    case 1: return "Mostly clear";
    case 2: return "Partly cloudy";
    case 3: return "Overcast";
    case 45: case 48: return "Fog";
    case 51: case 53: case 55: return "Drizzle";
    case 56: case 57: return "Freezing drizzle";
    case 61: case 63: case 65: return "Rain";
    case 66: case 67: return "Freezing rain";
    case 71: case 73: case 75: case 77: return "Snow";
    case 80: case 81: case 82: return "Rain showers";
    case 85: case 86: return "Snow showers";
    case 95: case 96: case 99: return "Thunderstorms";
    default: return "Weather update";
    }
}

// Wrap complete words. A word longer than a whole line can continue on the next.
int wrap(const char* text, unsigned columns, char lines[][22], int maxLines) {
    int count = 0;
    while (*text && count < maxLines) {
        while (*text == ' ') ++text;
        if (!*text) break;
        unsigned n = 0;
        while (n < columns && text[n]) ++n;
        if (text[n] && text[n] != ' ') {
            unsigned br = n;
            while (br && text[br-1] != ' ') --br;
            if (br) n = br;
        }
        memcpy(lines[count],text,n);
        text += n;
        while (n && lines[count][n-1] == ' ') --n;
        lines[count++][n] = 0;
    }
    return count;
}

void tickerHeading(bool crypto, const TickerEntry& entry) {
    const char* symbol = entry.symbol;
    const char* alias = entry.displayName;
    while (*alias == ' ') ++alias;
    if (*alias) {
        char lines[4][22];
        int rows = wrap(alias,10,lines,4);
        int scale = 2;
        if (rows == 1 && strlen(lines[0]) <= 7) scale = 3;
        if (rows > 3) {
            rows = wrap(alias,20,lines,4);
            scale = 1;
        }
        int step = scale * 7 + 2;
        int top = 23 + (44 - (rows * step - 2)) / 2;
        for (int i=0; i<rows; ++i) panel::centered(top+i*step,lines[i],scale);
        panel::centered(70,symbol);
        return;
    }
    const bool sp500 = !crypto && strcmp(symbol,"^GSPC") == 0;
    const char* name = sp500 ? "S&P 500" : symbol;
    const int scale = strlen(name) <= 7 ? 3 : strlen(name) <= 10 ? 2 : 1;
    panel::centered(35,name,scale);
    const char* subtitle = crypto ? "DIGITAL ASSET" : "MARKET QUOTE";
    if (sp500) subtitle = "US EQUITIES";
    else if (!crypto && strcmp(symbol, "AVEX") == 0) subtitle = "AEVEX";
    else if (crypto && strcmp(symbol, "BTC") == 0) subtitle = "BITCOIN";
    else if (crypto && strcmp(symbol, "ETH") == 0) subtitle = "ETHEREUM";
    panel::centered(62,subtitle);
}

void masthead(const char* label) {
    panel::clear();
    panel::text(5, 7, label);
    panel::line(5, 19, 122, 19);
}

uint32_t sequence(uint32_t sceneMs, uint8_t slot, uint32_t interval, uint32_t& previous, uint32_t& base) {
    if (sceneMs < previous) ++base;
    previous = sceneMs;
    return base + slot + sceneMs / interval;
}

// Original monochrome studies that keep the gallery frame animated offline.
// Importing gallery clips installs the actual artwork in flash at build time.
void phaseField(uint32_t sceneMs, uint32_t seed) {
    const float t = (sceneMs % 3600000) * 0.001f;
    const float offset = float(seed % 7919) / 256.f;
    switch (seed % 3) {
    case 0: // Camera moving through a bank of bent wire hoops.
        for (int i = 0; i < 20; ++i) {
            float u = fmodf(i + t * 2.8f, 20.f) / 20.f;
            float radius = 5.f + u * u * 168.f;
            float cx = 64 + 26 * sinf(t * .48f + u * 3.5f + offset);
            float cy = 128 + 36 * cosf(t * .32f + u * 4.f + offset);
            int px = 0, py = 0;
            for (int j = 0; j <= 40; ++j) {
                float a = j * (2.f * PI / 40.f);
                int x = lroundf(cx + radius * cosf(a));
                int y = lroundf(cy + radius * sinf(a) * (1.1f + .14f * sinf(3*a+t)));
                if (j) panel::line(px, py, x, y);
                px = x; py = y;
            }
        }
        break;
    case 1: // Scanline interference moving across a pair of wavefronts.
        for (int y = -15; y < 275; y += 5) {
            int lastY = 0;
            for (int x = 0; x <= 128; x += 2) {
                float s = .075f * x + .021f * y + offset;
                int yy = y + lroundf(10*sinf(s+t) + 8*cosf(.85f*s+.04f*y-.6f*t));
                if (x) panel::line(x-2, lastY, x, yy);
                lastY = yy;
            }
        }
        break;
    default: // A standing wave traced by two detuned oscillators.
        for (int layer = 0; layer < 6; ++layer) {
            int px = 0, py = 0;
            for (int i = 0; i <= 200; ++i) {
                float a = i * (2.f * PI / 200.f);
                float k = layer * .075f;
                int x = 64 + lroundf((57 - 2*layer)*sinf(3*a+.43f*t+offset+k));
                int y = 128 + lroundf((116 - 4*layer)*sinf(4*a-.32f*t+k));
                if (i) panel::line(px, py, x, y);
                px = x; py = y;
            }
        }
        break;
    }
}
}


void content::begin() {}

const char* content::galleryStatus() {
    return localGallery ? "Bundled Immanence sketches" : live_gallery::status();
}

void content::tick(const ShowSettings& show, uint16_t mask) {
    localGallery = show.galleryUrl.isEmpty() || show.galleryUrl == "https://immanencepure.xyz" ||
                   show.galleryUrl == "https://immanencepure.xyz/";
    live_gallery::configure(show.galleryUrl, !localGallery && (mask & (1u<<5)));
    feeds::configure(show,mask);
}

void content::ticker(uint32_t sceneMs, uint8_t slot, bool crypto) {
    static uint32_t previous[2]{UINT32_MAX,UINT32_MAX}, base[2]{esp_random()%10,esp_random()%10};
    const uint32_t pick = sequence(sceneMs,slot,6000,previous[crypto],base[crypto]);
    Quote quote;
    feeds::Status status;
    TickerEntry entry;
    masthead(crypto ? "CRYPTO" : "MARKET");
    if (!feeds::quote(crypto,pick,entry,quote,status)) {
        panel::centered(122,"NO ENABLED SYMBOLS");
        return;
    }
    tickerHeading(crypto,entry);
    const char* provider = crypto ? "KRAKEN" : "YAHOO FINANCE";
    if (!quote.asOf) {
        panel::centered(123,feeds::waiting(status));
        panel::centered(239,provider);
        return;
    }
    char label[32];
    if (quote.price < 0.01f) snprintf(label,sizeof(label),"%.7g",double(quote.price));
    else snprintf(label,sizeof(label),"%.2f",double(quote.price));
    panel::centered(81,label,strlen(label)<=10 ? 2 : 1);
    panel::centered(103,(!crypto && entry.symbol[0]=='^') ? "POINTS" : quote.units);
    chart(quote);
    if (quote.count > 1) {
        const float change = 100.f * (quote.price / quote.close[0] - 1.f);
        snprintf(label,sizeof(label),"3 MO  %+.1f%%", double(change));
        panel::centered(212,label);
    }
    struct tm utc{};
    gmtime_r(&quote.asOf,&utc);
    strftime(label,sizeof(label),crypto ? "BAR %Y-%m-%d UTC" : "%m-%d %H:%M UTC",&utc);
    panel::centered(226,label);
    panel::centered(241,feeds::stale(status) ? (crypto ? "CACHED / KRAKEN" : "CACHED / YAHOO") : provider);
}

void content::weather(uint32_t) {
    feeds::Weather w;
    feeds::Status status;
    feeds::weather(w,status);
    masthead("LOCAL WEATHER");
    if (!w.asOf) {
        panel::centered(122,feeds::waiting(status));
        panel::centered(239,"OPEN-METEO");
        return;
    }
    char lines[3][22];
    int rows = wrap(w.place,20,lines,3);
    for (int i=0; i<rows; ++i) panel::centered(30+i*12,lines[i]);
    char label[40];
    snprintf(label,sizeof(label),"%.0f F",double(w.tempF));
    panel::centered(75,label,3);
    panel::centered(111,conditions(w.code));
    panel::line(8,137,119,137);
    snprintf(label,sizeof(label),"Humidity  %d%%",w.humidity);
    panel::centered(153,label);
    snprintf(label,sizeof(label),"Wind  %.0f mph",double(w.windMph));
    panel::centered(173,label);
    struct tm local{};
    localtime_r(&w.asOf,&local);
    strftime(label,sizeof(label),"%m/%d %H:%M local",&local);
    panel::centered(216,label);
    panel::centered(239,feeds::stale(status) ? "CACHED / OPEN-METEO" : "OPEN-METEO");
}

void content::news(uint32_t sceneMs, uint8_t slot) {
    static uint32_t previous=UINT32_MAX, base=0;
    const uint32_t pick = sequence(sceneMs,slot,14000,previous,base);
    masthead("BREAKING NEWS");
    char title[feeds::HeadlineBytes];
    unsigned index=0, count=0;
    feeds::Status status;
    if (!feeds::headline(pick,title,index,count,status)) {
        panel::centered(122,feeds::waiting(status));
        panel::centered(239,"BBC US & CANADA");
        return;
    }
    char label[24];
    snprintf(label,sizeof(label),"%s %u OF %u",feeds::stale(status) ? "CACHED" : "HEADLINE",index+1,count);
    panel::centered(32,label);
    char lines[12][22];
    int rows = wrap(title,10,lines,12);
    // Use large, stationary words whenever the full title fits. Longer titles
    // move to the compact typography, preserving context and attribution.
    int scale = rows <= 9 ? 2 : 1;
    if (scale == 1) rows = wrap(title,20,lines,12);
    const int step = scale == 2 ? 19 : 13;
    int y = 49 + (172-rows*step)/2;
    for (int i=0; i<rows; ++i) panel::centered(y+i*step,lines[i],scale);
    panel::line(8,223,119,223);
    panel::centered(239,"BBC US & CANADA");
}

void content::gallery(uint32_t sceneMs, uint32_t sceneSeed) {
    panel::clear();
    if (live_gallery::draw(sceneMs, sceneSeed)) return;
#ifdef VFD_IMPORTED_GALLERY
    const auto& clip = gallery_media::clips[sceneSeed % gallery_media::count];
    const uint32_t frame = (sceneMs / clip.periodMs) % clip.frames;
    const int stride = (clip.width + 7) / 8;
    const uint8_t* data = clip.data + size_t(frame) * stride * clip.height;
    const int ox = (panel::Width - clip.width) / 2, oy = (panel::Height - clip.height) / 2;
    for (int y = 0; y < clip.height; ++y) {
        for (int x = 0; x < clip.width; ++x) {
            if (data[y * stride + x / 8] & (0x80 >> (x & 7))) panel::pixel(ox+x, oy+y);
        }
    }
#else
    if (!sketch_gallery::draw(sceneMs, sceneSeed)) phaseField(sceneMs, sceneSeed);
#endif
}
