#include <algorithm>
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include <cJSON.h>
#include "feeds.h"

#ifdef _WIN32
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#else
#include <strings.h>
#endif

#define strlcpy fixtureCopy
size_t fixtureCopy(char* dst, const char* src, size_t length) {
    snprintf(dst, length, "%s", src);
    return strlen(src);
}

struct String : std::string {
    using std::string::string;
    using std::string::operator=;
    String(const std::string& s) : std::string(s) {}
    explicit String(unsigned long n) : std::string(std::to_string(n)) {}
    String(double value, int precision) {
        char buf[48];
        snprintf(buf, sizeof(buf), "%.*f", precision, value);
        assign(buf);
    }
    bool isEmpty() const { return empty(); }
    bool equalsIgnoreCase(const char* text) const { return strcasecmp(c_str(), text) == 0; }
    int indexOf(char c, int start) const {
        const auto match = find(c, start);
        return match == npos ? -1 : static_cast<int>(match);
    }
    String substring(int start) const { return substr(start); }
    String substring(int start, int end) const { return substr(start, end - start); }
    void trim() {
        const auto start = find_first_not_of(' ');
        if (start == npos) clear();
        else *this = substr(start, find_last_not_of(' ') - start + 1);
    }
};

using namespace feeds;
constexpr int64_t validEpoch = 1704067200;
constexpr int badData = -2, unknownLocation = -3, unknownSymbol = -4;
using Document = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;
String marketReply, geoReply, weatherReply, requestUrl;
int geocodes = 0;
struct Body { std::unique_ptr<char[]> data; };
const char* newsReply = "";
int newsStatus = 200, newsRequests = 0;
int get(const char* url, size_t limit, Body& body, bool rss) {
    requestUrl = url;
    ++newsRequests;
    assert(rss && limit > strlen(newsReply));
    body.data.reset(new char[strlen(newsReply) + 1]);
    strcpy(body.data.get(), newsReply);
    return newsStatus;
}

int getJson(const String& url, size_t, Document& doc) {
    requestUrl = url;
    if (url.find("geocoding") != String::npos) {
        ++geocodes;
        doc.reset(cJSON_Parse(geoReply.c_str()));
    } else if (url.find("forecast") != String::npos) doc.reset(cJSON_Parse(weatherReply.c_str()));
    else doc.reset(cJSON_Parse(marketReply.c_str()));
    return doc ? 200 : badData;
}
#include "settings.h"
namespace panel {
struct Label { int y; std::string text; int scale; };
std::vector<Label> labels;
void centered(int y, const char* text, int scale = 1) { labels.push_back({y,text,scale}); }
}
#include "provider.inc"
#define portENTER_CRITICAL(lock)
#define portEXIT_CRITICAL(lock)
#include "assignments.inc"

void checkAliases() {
    TickerEntry entries[TickerCount]{};
    entries[0] = {"GC=F",true,"GOLD"};
    entries[1] = {"MSFT",true,""};
    assert(setTickerRows(0,entries,true));
    int goldJob = quoteRows[0].job;
    quotes[goldJob].count = 2;
    quotes[goldJob].price = 99;
    quotes[goldJob].close[1] = 97;
    jobs[goldJob].status.received = 123;
    jobs[goldJob].status.result = 200;
    jobs[goldJob].due = 456;
    jobs[goldJob].attempted = true;
    strcpy(entries[0].displayName,"Gold futures");
    setTickerRows(0,entries,true);
    assert(quoteRows[0].job == goldJob && jobs[goldJob].due == 456 && jobs[goldJob].attempted);
    std::swap(entries[0],entries[1]);
    entries[0] = {"AAPL",true,"Apple"};
    setTickerRows(0,entries,true);
    assert(quoteRows[1].job == goldJob);
    Quote q;
    Status status;
    TickerEntry view;
    assert(quote(false,1,view,q,status));
    assert(!strcmp(view.symbol,"GC=F") && !strcmp(view.displayName,"Gold futures"));
    assert(q.count==2 && q.price==99 && q.close[1]==97 && status.received==123);
    assert(quote(false,0,view,q,status) && q.price==0 && !strcmp(view.symbol,"AAPL"));
    // A second alias for a symbol is a valid, independently toggled row.
    entries[2] = {"GC=F",true,"Metal"};
    entries[1].enabled = false;
    setTickerRows(0,entries,true);
    assert(quote(false,1,view,q,status) && !strcmp(view.displayName,"Metal") && !strcmp(view.symbol,"GC=F"));

    TickerEntry digital[TickerCount]{};
    digital[0] = {"BTC",true,"Bitcoin reserve"};
    assert(setTickerRows(cryptoBegin,digital,true));
    assert(quote(true,0,view,q,status) && !strcmp(view.displayName,"Bitcoin reserve"));
    panel::labels.clear();
    tickerHeading(true,view);
    assert(panel::labels.back().text == "BTC");
    view = {"GC=F",true,"GOLD"};
    panel::labels.clear();
    tickerHeading(false,view);
    assert(panel::labels.front().text == "GOLD" && panel::labels.front().scale == 3);
    for (const char* alias : {"Worldwide precious metal", "ABCDEFGHIJKLMNOPQRSTUVWX", "1234 1234567 1234 123456"}) {
        strcpy(view.displayName,alias);
        panel::labels.clear();
        tickerHeading(false,view);
        std::string message;
        int previous = 20;
        for (const auto& line : panel::labels) {
            assert(line.y >= previous && line.text.size()*6*line.scale-line.scale <= 128);
            previous = line.y + 7*line.scale;
            if (line.text != "GC=F") message += line.text;
        }
        message.erase(std::remove(message.begin(),message.end(),' '),message.end());
        std::string expected(alias);
        expected.erase(std::remove(expected.begin(),expected.end(),' '),expected.end());
        assert(message==expected && previous <= 81 && panel::labels.back().text=="GC=F");
    }
    view = {"^GSPC",true,""};
    panel::labels.clear();
    tickerHeading(false,view);
    assert(panel::labels[0].text=="S&P 500" && panel::labels[1].text=="US EQUITIES");
}

void checkQuotes() {
    Quote q;
    marketReply = R"({"chart":{"result":[{"meta":{"regularMarketPrice":99.5,"regularMarketTime":1730333500,"currency":"GBP"},"timestamp":[1730200000,1730300000,1730310000],"indicators":{"quote":[{"close":[65.25,null,66.75]}]}}]}})";
    assert(fetchQuote(false,"^GSPC",q) == 200 && q.count == 2 && q.price == 99.5 && !strcmp(q.units,"GBP"));
    assert(requestUrl.find("%5EGSPC") != String::npos);
    q = {};
    marketReply = R"({"error":[],"result":{"XXBTZUSD":[[1730200000,0,0,0,"16.50"],[1730300000,0,0,0,"18.25"]],"last":1730300000}})";
    assert(fetchQuote(true,"BTC",q) == 200 && q.count == 2 && q.price == 18.25 && !strcmp(q.units,"USD"));
    assert(requestUrl.find("XBTUSD") != String::npos);
    marketReply = R"({"error":["EQuery:Unknown asset pair"]})";
    assert(fetchQuote(true,"UNKNOWN",q) == unknownSymbol);
    marketReply = R"({"error":["EAPI:Rate limit exceeded"]})";
    assert(fetchQuote(true,"XMR",q) == 429);
}

void checkWeather() {
    Place p;
    assert(resolvePlace("Riverview, Florida, USA",p) == 200 && geocodes == 0 && p.lat > 27.8 && p.lon < -82.3);
    assert(resolvePlace(" 47.3 , -88.1 ",p) == 200 && p.lat == 47.3 && p.lon == -88.1);
    geoReply = R"({"results":[{"name":"Springfield","admin1":"Illinois","country":"United States","country_code":"US","latitude":40,"longitude":-89},{"name":"Springfield","admin1":"Massachusetts","country":"United States","country_code":"US","latitude":42,"longitude":-72}]})";
    assert(resolvePlace("Springfield, MA, USA",p) == 200 && p.lat == 42);
    assert(resolvePlace("Springfield, Florida, USA",p) == unknownLocation);
    assert(resolvePlace("Springfield, UK",p) == unknownLocation);
    assert(resolvePlace("Springfield,,US",p) == unknownLocation);
    weatherReply = R"({"current":{"temperature_2m":63.25,"relative_humidity_2m":72,"wind_speed_10m":8.5,"weather_code":3,"time":1730333500}})";
    Weather weather;
    int before = geocodes;
    assert(fetchWeather("Springfield, MA, USA",weather) == 200 && geocodes == before+1);
    assert(weather.humidity == 72 && weather.windMph == 8.5);
    assert(fetchWeather("Springfield, MA, USA",weather) == 200 && geocodes == before+1);
    assert(requestUrl.find("latitude=42.00000") != String::npos);
    weatherReply = R"({"current":{"temperature_2m":null}})";
    assert(fetchWeather("Riverview, Florida, USA",weather) == badData);
}

void checkHeadlines() {
    Headlines headlines;
    const char* xml = u8R"(<rss><channel><title>Header</title><item><title><![CDATA[City’s A &amp; B — update]]></title></item><item><title>Another &#x2019;one&#39;</title></item><item><description>No title</description></item><item><title>Partial)";
    newsReply = xml;
    assert(fetchNews(headlines) == 200 && headlines.count == 2);
    assert(requestUrl == "https://feeds.bbci.co.uk/news/world/us_and_canada/rss.xml");
    newsStatus = 503;
    assert(fetchNews(headlines) == 503 && headlines.count == 2 && newsRequests == 2);
    assert(!strcmp(headlines.titles[0],"City's A & B - update"));
    assert(!strcmp(headlines.titles[1],"Another 'one'"));
    std::string feed;
    for (int i=0; i<12; ++i) {
        feed += "<item><title>Story " + std::to_string(i);
        if (i < 5) feed.append(70, 'x');
        feed += "</title></item>";
    }
    headlines = {};
    assert(parseNews(feed.c_str(),headlines) == 200 && headlines.count == 6);
    assert(!strncmp(headlines.titles[0],"Story 0",7));
    assert(!strcmp(headlines.titles[1],"Story 5") && !strcmp(headlines.titles[5],"Story 9"));
    char lines[12][22];
    assert(wrap("City closes bridge for repairs",10,lines,12) == 4);
    assert(!strcmp(lines[0],"City") && !strcmp(lines[1],"closes") && !strcmp(lines[2],"bridge for"));
}

int main() {
    checkAliases();
    checkQuotes();
    checkWeather();
    checkHeadlines();
    puts("Market, crypto, geocoding, weather, RSS selection, and headline layout fixtures passed.");
}
