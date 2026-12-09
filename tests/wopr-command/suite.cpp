// From the project root: c++ -std=c++17 -O2 tests/wopr-command/suite.cpp -o command-test
#include "../../src/gfx/wopr_command.cpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <array>
#include <cassert>
#include <cstring>

namespace {
std::array<uint8_t, panel::Width*panel::Height> pixels;
bool upperPlot = false, winnerLabel = false, noneValue = false;
const char* countryRows[2]{};
unsigned countryCount = 0;
}
namespace panel {
void clear() { pixels.fill(0); }
void pixel(int x, int y) {
    assert(x >= 0 && x < Width && y >= 0 && y < Height);
    if (upperPlot) assert(y < 128);
    pixels[y*Width+x] = 1;
}
void line(int x1,int y1,int x2,int y2) {
    int dx=std::abs(x2-x1), dy=-std::abs(y2-y1), err=dx+dy;
    const int sx=x1<x2?1:-1, sy=y1<y2?1:-1;
    for (;;) {
        pixel(x1,y1);
        if (x1==x2 && y1==y2) return;
        const int twice=2*err;
        if (twice>=dy) { err+=dy; x1+=sx; }
        if (twice<=dx) { err+=dx; y1+=sy; }
    }
}
void rect(int x,int y,int w,int h) {
    line(x,y,x+w-1,y); line(x,y+h-1,x+w-1,y+h-1);
    line(x,y,x,y+h-1); line(x+w-1,y,x+w-1,y+h-1);
}
void fill(int x,int y,int w,int h) {
    for (int i=0;i<h;++i) line(x,y+i,x+w-1,y+i);
}
void text(int x,int y,const char* s,int scale) {
    assert(x >= 0 && y >= 0 && size_t(x) + std::strlen(s)*6*scale-scale <= Width);
    assert(y+7*scale <= Height);
    if (y >= 181 && y < 228 && scale == 2) {
        assert(countryCount < 2);
        countryRows[countryCount++] = s;
    }
    if (!std::strcmp(s,"WINNER:")) winnerLabel = y >= 128;
    if (!std::strcmp(s,"NONE")) noneValue = y >= 128;
}
}

int main() {
    std::array<bool,count> seen{};
    for (unsigned seed=0; seed<200; ++seed) {
        for (uint32_t duration : {0U, 80U, 16500U, UINT32_MAX}) {
            const Exercise plan=prepare(seed,duration);
            assert(plan.sections >= 3 && plan.sections <= 5);
            bool visited[6][count]{};
            for (unsigned section=0; section<plan.sections; ++section) {
                const auto start=section ? plan.stop[section-1] : 0;
                bool concurrent[count]{};
                for (unsigned slot=0;slot<6;++slot) {
                    const auto a=frameAt(start,seed,slot,duration);
                    // An unrelated run cannot affect late arrivals on this run.
                    frameAt(UINT32_MAX,~seed,slot,0);
                    const auto b=frameAt(plan.stop[section]-1,seed,slot,duration);
                    assert(a.scenario < count && a.scenario == b.scenario);
                    assert(a.age == 0 && plan.stop[section]-start == b.age+1);
                    assert(!concurrent[a.scenario] && !visited[slot][a.scenario]);
                    concurrent[a.scenario]=visited[slot][a.scenario]=seen[a.scenario]=true;
                    assert(frameAt(start+plan.stop[plan.sections-1],seed,slot,duration).scenario == a.scenario);
                }
            }
        }
    }
    for (unsigned id=0; id<count; ++id) {
        assert(seen[id]);
        Frame f{uint8_t(id),0};
        upperPlot=true;
        panel::clear();
        plot(scenarios[id],f,704,2);
        const auto initial=pixels;
        assert(std::count(initial.begin(),initial.end(),uint8_t(1))>150);
        f.age=377;
        panel::clear();
        plot(scenarios[id],f,704,2);
        assert(pixels != initial);
        upperPlot=false;
        winnerLabel=noneValue=false;
        countryCount=0;
        readout(scenarios[id],f);
        assert(winnerLabel && noneValue);
        assert(countryCount == (scenarios[id].countryB ? 2U : 1U));
        assert(std::strcmp(countryRows[0],scenarios[id].countryA)==0);
        if (countryCount == 2) assert(std::strcmp(countryRows[1],scenarios[id].countryB)==0);
    }
    countryCount=0;
    wopr_command::draw(2281,514,-1,0);
    const auto standalone=pixels;
    countryCount=0;
    wopr_command::draw(2281,514,0,0);
    assert(standalone==pixels);
    std::puts("Passed 20 scenarios, 200 shared seeds, bounds, animation and standalone checks.");
}
