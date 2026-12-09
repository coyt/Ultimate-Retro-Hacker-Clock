#include "wopr_command.h"
#include "../panel.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "wopr_maps.inc"

namespace {
enum class Scope : uint8_t { Chart, Radar, Sector, Raster };
struct Scenario {
    const char* first;
    const char* second;
    const char* countryA;
    const char* countryB;
    Scope scope;
    uint8_t zoom;
};

// These entries from the film's strategy scroll identify one or two countries. The codenames
// and map plates belong to this artwork. See the transcription linked in README.
constexpr Scenario scenarios[] = {
    {"SILENT",   "ORBIT",    "ICELAND",   nullptr,    Scope::Chart,  100},
    {"GLASS",    "HORIZON",  "U.S.",      "USSR",     Scope::Radar,  125},
    {"TWIN",     "MIRROR",   "PORTUGAL",  nullptr,    Scope::Sector, 108},
    {"POLAR",    "VEIL",     "BURMA",     nullptr,    Scope::Raster, 148},
    {"AMBER",    "CIRCUIT",  "CUBA",      nullptr,    Scope::Radar,  110},
    {"TIDAL",    "LATTICE",  "AUSTRALIA", nullptr,    Scope::Chart,  128},
    {"PAPER",    "ECLIPSE",  "TURKEY",    nullptr,    Scope::Raster, 112},
    {"QUIET",    "BRIDGE",   "ZAIRE",     nullptr,    Scope::Sector, 135},
    {"ECHO",     "CHAMBER",  "EGYPT",     nullptr,    Scope::Radar,  147},
    {"SABLE",    "CURRENT",  "NICARAGUA", nullptr,    Scope::Raster, 123},
    {"LUNAR",    "RELAY",    "SUDAN",     nullptr,    Scope::Sector, 114},
    {"FROST",    "CHANNEL",  "INDIA",     "PAKISTAN", Scope::Chart,  145},
    {"COPPER",   "HALO",     "MEXICO",    nullptr,    Scope::Radar,  115},
    {"GHOST",    "SIGNAL",   "CHAD",      nullptr,    Scope::Raster, 135},
    {"NEON",     "DIVIDE",   "KENYA",     nullptr,    Scope::Sector, 100},
    {"VELVET",   "ARC",      "DENMARK",   nullptr,    Scope::Chart,  114},
    {"VIOLET",   "MERIDIAN", "CHILE",     nullptr,    Scope::Sector, 128},
    {"BROKEN",   "COMPASS",  "SPAIN",     nullptr,    Scope::Radar,  140},
    {"OBSIDIAN", "TIDE",     "CANADA",    nullptr,    Scope::Chart,  132},
    {"FINAL",    "PARALLAX", "NORWAY",    nullptr,    Scope::Raster, 100}
};
constexpr unsigned count = sizeof(scenarios) / sizeof(scenarios[0]);
static_assert(count == 20);

uint32_t mix(uint32_t value) {
    value ^= value >> 16;
    value *= 0x7feb352dU;
    value ^= value >> 15;
    value *= 0x846ca68bU;
    return value ^ (value >> 16);
}

struct Exercise {
    uint8_t order[count];
    uint8_t sections;
    uint32_t stop[5];
};
Exercise prepare(uint32_t seed, uint32_t duration) {
    Exercise plan{};
    for (unsigned i = 0; i < count; ++i) plan.order[i] = i;
    uint32_t state = mix(seed ^ 0xa85f319bU);
    for (unsigned i = count-1; i > 0; --i) {
        state = mix(state + i);
        std::swap(plan.order[i], plan.order[state % (i+1)]);
    }
    plan.sections = 3 + state % 3;
    // Keep short requested runs readable. Long runs and continuous holds
    // repeat the same 3..5 selected exercises with moving scope graphics.
    const uint32_t minCycle = plan.sections * 2200U;
    const uint32_t maxCycle = plan.sections * 7100U;
    const uint32_t cycle = duration ? std::clamp(duration, minCycle, maxCycle) : plan.sections * (4400U + state % 1200U);
    uint32_t totalWeight = 0;
    for (unsigned i = 0; i < plan.sections; ++i) {
        totalWeight += 12 + (mix(state+i) % 5);
        plan.stop[i] = totalWeight;
    }
    for (unsigned i = 0; i < plan.sections; ++i)
        plan.stop[i] = cycle * plan.stop[i] / totalWeight;
    return plan;
}

struct Frame {
    uint8_t scenario;
    uint32_t age;
};
Frame frameAt(uint32_t elapsed, uint32_t seed, unsigned slot, uint32_t duration) {
    static Exercise cached{};
    static uint32_t cachedSeed, cachedDuration;
    if (!cached.sections || seed != cachedSeed || duration != cachedDuration) {
        cached = prepare(seed, duration);
        cachedSeed = seed;
        cachedDuration = duration;
    }
    const uint32_t loop = elapsed % cached.stop[cached.sections-1];
    unsigned section = 0;
    while (loop >= cached.stop[section]) ++section;
    const uint32_t start = section ? cached.stop[section-1] : 0;
    // Blocks of six different cards. A slot cannot repeat until ten blocks
    // have passed (gcd(6,20)=2), well beyond the five sections of one run.
    return {cached.order[(section*6 + slot) % count], loop-start};
}

constexpr int xMin = 3, xMax = 124, yMin = 20, yMax = 123;
constexpr int cx = 63, cy = 71, scopeRadius = 49;
constexpr float tau = 6.283185307f;
struct Point { int x, y; };
struct View {
    Scope mode;
    bool inside(int x, int y) const {
        if (x < xMin || x > xMax || y < yMin || y > yMax) return false;
        const int dx = x-cx, dy = y-cy;
        return mode != Scope::Radar || dx*dx + dy*dy <= scopeRadius*(scopeRadius+1);
    }
    void dot(int x, int y) const { if (inside(x,y)) panel::pixel(x,y); }
    void stroke(Point a, Point b, unsigned dotted = 1) const {
        const int dx = std::abs(b.x-a.x), dy = -std::abs(b.y-a.y);
        int err = dx+dy;
        for (unsigned step = 0;; ++step) {
            if (step % dotted == 0) dot(a.x,a.y);
            if (a.x == b.x && a.y == b.y) break;
            const int twice = 2*err;
            if (twice >= dy) { err += dy; a.x += a.x < b.x ? 1 : -1; }
            if (twice <= dx) { err += dx; a.y += a.y < b.y ? 1 : -1; }
        }
    }
};

void ring(const View& view, Point c, int r, bool dashed) {
    int x = r, y = 0, error = 1-r;
    while (x >= y) {
        if (!dashed || y % 4 < 2) {
            view.dot(c.x+x,c.y+y); view.dot(c.x+y,c.y+x);
            view.dot(c.x-x,c.y+y); view.dot(c.x-y,c.y+x);
            view.dot(c.x+x,c.y-y); view.dot(c.x+y,c.y-x);
            view.dot(c.x-x,c.y-y); view.dot(c.x-y,c.y-x);
        }
        ++y;
        if (error < 0) error += 2*y+1;
        else { --x; error += 2*(y-x)+1; }
    }
}
void grid(const View& v, unsigned scenario, int zoom, uint32_t variant) {
    const int panX = int(variant % 13)-6, panY = int((variant >> 8) % 11)-5;
    // Compute the horizontal samples once per frame. Camera scale and framing
    // stay constant within a scenario while the trace and sweep move over it.
    int xTable[xMax-xMin+1];
    for (int x = xMin; x <= xMax; ++x)
        xTable[x-xMin] = 54 + panX + (x-cx)*92/zoom;
    for (int y = yMin; y <= yMax; ++y) {
        const int mapY = 37 + panY + (y-cy)*82/zoom;
        for (int x = xMin; x <= xMax; ++x) {
            if (!v.inside(x,y)) continue;
            const bool graticule = (x-8)%17 == 0 && (y-26)%16 == 0;
            if (graticule || wopr_command_atlas::ink(scenario,xTable[x-xMin],mapY)) panel::pixel(x,y);
        }
    }
}

void brackets() {
    for (int x : {xMin,xMax}) for (int y : {yMin,yMax}) {
        panel::line(x,y, x+(x==xMin?7:-7), y);
        panel::line(x,y, x, y+(y==yMin?6:-6));
    }
    for (int x = xMin+16; x < xMax-6; x += 16) {
        panel::line(x,yMin,x,yMin+1);
        panel::line(x,yMax-1,x,yMax);
    }
}
Point radial(Point center, float angle, int distance) {
    return {center.x + int(std::lround(std::cos(angle)*distance)),
            center.y + int(std::lround(std::sin(angle)*distance))};
}
void sweep(const View& v, uint32_t age, uint32_t variant) {
    const unsigned period = 1580 + (variant >> 4) % 840;
    const unsigned phase = (age + variant%period) % period;
    if (v.mode == Scope::Radar) {
        const Point center{cx,cy};
        ring(v,center,scopeRadius,false);
        ring(v,center,scopeRadius/2,true);
        const float angle = tau*phase/period;
        v.stroke(center,radial(center,angle,scopeRadius));
        v.stroke(radial(center,angle-0.21f,19),radial(center,angle-0.21f,scopeRadius-1),3);
        return;
    }
    brackets();
    if (v.mode == Scope::Sector) {
        const Point center{int(variant%2 ? 12 : 115),115};
        ring(v,center,33,true);
        ring(v,center,62,true);
        ring(v,center,91,true);
        const float base = center.x < cx ? -1.48f : -3.05f;
        const float angle = base + 1.35f * (0.5f - 0.5f*std::cos(tau*phase/period));
        v.stroke(center,radial(center,angle,120),2);
    } else if (v.mode == Scope::Raster) {
        const int cut = 5 + (118 * phase)/period;
        v.stroke({cut,24},{cut,119},2);
        v.stroke({cut-3,29},{cut-3,113},5);
        v.stroke({cut-2,22},{cut+2,22});
    } else {
        for (int x = 12; x <= 116; x += 8) v.dot(x,cy);
        for (int y = 28; y <= 115; y += 8) v.dot(cx,y);
    }
}

Point curve(Point a, Point c, Point b, int t) {
    constexpr int span = 64;
    const int u = span-t;
    return {(u*u*a.x + 2*u*t*c.x + t*t*b.x)/4096,
            (u*u*a.y + 2*u*t*c.y + t*t*b.y)/4096};
}
void route(const View& v, Point a, Point b, Point control, uint32_t age, unsigned period, bool ghost) {
    const int head = int(age % period)*64/period;
    Point prev = a;
    for (int t = 2; t <= 64; t += 2) {
        const Point next = curve(a,control,b,t);
        if (!ghost || ((t / 2) & 1)) {
            if (t <= head && t >= head-16) v.stroke(prev,next);
            else v.dot(next.x,next.y);
        }
        prev = next;
    }
    const Point p = curve(a,control,b,head);
    v.dot(p.x,p.y); v.dot(p.x+1,p.y); v.dot(p.x,p.y+1);
    if (!ghost) {
        v.dot(p.x-1,p.y); v.dot(p.x,p.y-1);
        ring(v,b,3 + (age % 900)*10/900,true);
    }
}
void glyph(const View& v, Point p, bool diamond) {
    if (diamond) {
        v.stroke({p.x,p.y-3},{p.x+3,p.y}); v.stroke({p.x+3,p.y},{p.x,p.y+3});
        v.stroke({p.x,p.y+3},{p.x-3,p.y}); v.stroke({p.x-3,p.y},{p.x,p.y-3});
    } else {
        v.stroke({p.x-2,p.y-2},{p.x+2,p.y-2}); v.stroke({p.x+2,p.y-2},{p.x+2,p.y+2});
        v.stroke({p.x+2,p.y+2},{p.x-2,p.y+2}); v.stroke({p.x-2,p.y+2},{p.x-2,p.y-2});
    }
}
void plot(const Scenario& s, const Frame& frame, uint32_t seed, unsigned slot) {
    const View view{s.scope};
    const uint32_t v = mix(seed + frame.scenario * 73U + slot*131U);
    grid(view,frame.scenario,s.zoom,v);
    sweep(view,frame.age,v);
    // Rotate the entire local composition together, keeping traces, endpoint
    // symbols and echoes registered as the camera changes between exercises.
    const float angle = tau*float((v>>7)%24)/24;
    const float cs = std::cos(angle), sn = std::sin(angle);
    auto project = [cs,sn](int x,int y) -> Point {
        return {cx+int(std::lround(x*cs-y*sn)), cy+int(std::lround(x*sn+y*cs))};
    };
    const Point a = project(-32-int(v%9), 8+int((v>>4)%12));
    const Point b = project(30+int((v>>10)%10), -9-int((v>>16)%14));
    const Point bend = project(int((v>>20)%25)-12, -34-int((v>>5)%9));
    const unsigned period = 970 + (v >> 15) % 780;
    route(view,a,b,bend,frame.age,period,false);
    switch ((v>>25)%5) {
    case 0: // A second trail returns on the other side of the field.
        route(view,b,a,project(6,43),frame.age+270,period+310,true);
        break;
    case 1: // Three inbound signals converge on one relay.
        route(view,project(-22,-31),b,project(-4,-7),frame.age+330,period+210,true);
        route(view,project(8,36),b,project(35,16),frame.age+90,period+420,true);
        break;
    case 2: // The plotted signal splits into a fan of three branches.
        route(view,a,project(15,35),project(-18,43),frame.age+110,period+150,true);
        route(view,a,project(33,19),project(-3,0),frame.age+430,period+330,true);
        break;
    case 3: // A separate two-leg trace crosses the primary arc.
        route(view,project(-21,-35),project(26,27),project(2,22),frame.age+200,period+80,true);
        break;
    default: // An off-axis oval switches back through a third station.
        route(view,b,project(9,35),project(42,11),frame.age+120,period+180,true);
        route(view,project(9,35),a,project(-19,38),frame.age+390,period+250,true);
        break;
    }
    glyph(view,a,true);
    glyph(view,b,false);
}

void readout(const Scenario& s, const Frame& f) {
    panel::text(3,2,"WOPR",2);
    const char* label = s.scope == Scope::Chart ? "PLOT" : s.scope == Scope::Radar ? "RADAR" :
                        s.scope == Scope::Sector ? "SECTOR" : "RASTER";
    panel::text(55,8,label);
    const unsigned tenths = (s.zoom+5)/10;
    char magnification[] = {char('0'+tenths/10),'.',char('0'+tenths%10),'X','\0'};
    panel::text(102,8,magnification);
    panel::line(3,127,124,127);
    panel::text(4,133,"STRATEGY");
    char id[9];
    std::snprintf(id,sizeof(id),"SIM %02u",unsigned(f.scenario)+1);
    panel::text(87,133,id);
    panel::text(4,145,s.first,2);
    panel::text(4,162,s.second,2);
    for (int x=4; x<=123; x+=3) panel::pixel(x,181);
    // Keep single-country entries legible without assigning another country to the scene.
    const int rowY = s.countryB ? 186 : 200;
    const int markY = rowY + 6;
    panel::line(5,markY,9,markY-4); panel::line(9,markY-4,13,markY);
    panel::line(13,markY,9,markY+4); panel::line(9,markY+4,5,markY);
    panel::text(20,rowY,s.countryA,2);
    if (s.countryB) {
        panel::rect(6,211,7,7);
        panel::text(20,207,s.countryB,2);
    } else {
        panel::text(4,185,"COUNTRY");
    }
    panel::line(3,228,124,228);
    panel::text(4,239,"WINNER:");
    panel::text(77,235,"NONE",2);
}
}

void wopr_command::draw(uint32_t elapsedMs, uint32_t seed, int slot, uint32_t durationMs) {
    const unsigned position = slot >= 0 && slot < 6 ? unsigned(slot) : 0;
    const Frame frame = frameAt(elapsedMs,seed,position,durationMs);
    const Scenario& s = scenarios[frame.scenario];
    panel::clear();
    plot(s,frame,seed,position);
    readout(s,frame);
}
