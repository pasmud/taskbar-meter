// Render documentation examples using the application's GDI drawing code and
// generated data. No system readings or desktop pixels enter these images.
#define NOMINMAX
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <objidl.h>
#include <algorithm>
using std::min;
using std::max;
#pragma warning(push)
#pragma warning(disable:4458) // Windows SDK GDI+ headers
#include <gdiplus.h>
#pragma warning(pop)
#include <cassert>
#pragma comment(lib, "gdiplus.lib")
#include "../TaskbarMeter.cpp"

void writePng(Panel &surface, const wchar_t *name){
    const CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    GdiFlush();
    auto previous=SelectObject(surface.mem,surface.prior);
    {
        Gdiplus::Bitmap bmp(surface.image,nullptr);
        if(bmp.Save(name,&png,nullptr)!=Gdiplus::Ok)std::abort();
    }
    SelectObject(surface.mem,previous);
}

void testCounters(){
    Traffic t;
    assert(t.measure(1000,{{1,{5400,3400}}}).down<0);
    auto speed=t.measure(3000,{{1,{6400,3500}},{2,{500000,800000}}});
    assert(speed.down==500 && speed.up==50);
    speed=t.measure(4000,{{1,{6500,3600}},{2,{500500,800050}}});
    assert(speed.down==600 && speed.up==150);
    speed=t.measure(5000,{{1,{10,20}}});
    assert(speed.down==0 && speed.up==0);
    assert(rateText(0)==L"0 B/s" && rateText(999)==L"999 B/s");
    assert(rateText(1000)==L"1.0 kB/s" && rateText(999999)==L"1.0 MB/s");
    assert(rateText(8700000000)==L"8.7 GB/s");
    History timeline;
    timeline.reset(1000);
    timeline.push(3000,{100,0,-1,20,10,0},{2000,500});
    timeline.push(62000,{0,100,60,10,0,10},{0,100});
    auto s=timeline.summarize();
    assert(s.end-s.start==60000 && s.peak[0]==100 && s.peak[6]==2000);
    assert(std::abs(s.mean[0]-100./60.)<.001 && s.mean[2]==60);
    timeline.push(64000,{0,0,0,0,0,0},{0,0});
    s=timeline.summarize();
    assert(s.peak[0]==0 && s.peak[6]==0 && timeline.samples.size()==2);
    timeline.reset(64000);
    assert(timeline.samples.empty() && timeline.summarize().mean[0]<0);
    puts("PASS: traffic deltas, adapter changes, units, missing data, weighted window, expiry and reset");
}

int main(){
    testCounters();
    Gdiplus::GdiplusStartupInput init;
    ULONG_PTR key;
    if(Gdiplus::GdiplusStartup(&key,&init,nullptr)!=Gdiplus::Ok)return 1;
    panel.resize(552,80,192);
    card.resize(716,652,192);
    history.reset(1000);
    unsigned int rng=357;
    auto jitter=[&](int m){rng=1664525u*rng+1013904223u;return int((rng>>8)%unsigned(m));};
    for(int i=1;i<=71;i++){
        double peak=exp(-pow((i%19-9)/3.,2.));
        Readings v{17+jitter(16)+int(peak*41),46+jitter(3)+int(3*sin(i*.14)),
            8+jitter(9)+int(peak*14),jitter(12)+int(peak*54),jitter(4),jitter(9)};
        Rates net{170000.+jitter(390000)+peak*6200000.,45000.+jitter(130000)+peak*480000.};
        history.push((i+1)*1000,v,net);
        if(i<60)continue;
        panel.draw(v,net);
        wchar_t file[30];swprintf_s(file,L"frame%02d.png",i-60);
        writePng(panel,file);
        if(i==60){
            card.drawCard(history);
            writePng(card,L"summary.png");
        }
    }
    panel.resize(276,40,96);
    panel.draw({100,100,100,100,100,100},{999000000.,999000000000.});
    writePng(panel,L"full.png");
    panel.resize(345,50,120);
    panel.draw({100,100,100,100,100,100},{999000000.,999000000000.});
    writePng(panel,L"scaled.png");
    panel.resize(276,40,96);
    panel.light=true;
    panel.draw({24,51,7,4,0,81},{1340000,84300});
    writePng(panel,L"light.png");
    Gdiplus::GdiplusShutdown(key);
}
