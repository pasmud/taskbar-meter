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
#include <crtdbg.h>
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

// These transparent fixtures never activate or take input. Give place() the
// candidate window explicitly so the test doesn't move focus on the desktop.
HWND fixture(const RECT &r) {
    auto window=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
        L"STATIC",L"",WS_POPUP,r.left,r.top,r.right-r.left,r.bottom-r.top,
        nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(window);
    assert(SetLayeredWindowAttributes(window,0,0,LWA_ALPHA));
    ShowWindow(window,SW_SHOWNOACTIVATE);
    return window;
}

BOOL CALLBACK otherDisplay(HMONITOR monitor,HDC,LPRECT rect,LPARAM result){
    if(monitor==placement.monitor)return TRUE;
    *reinterpret_cast<RECT*>(result)=*rect;
    return FALSE;
}

void testFullscreen(){
    RECT primary={0,0,1920,1080};
    assert(coversScreen(primary,primary));
    assert(coversScreen({1,0,1919,1079},primary));
    assert(coversScreen({-1920,0,1920,1080},primary));
    assert(!coversScreen({-8,-8,1928,1040},primary));
    assert(!coversScreen({-1920,0,0,1080},primary));
    assert(coversScreen({-1920,0,0,1080},{-1920,0,0,1080}));
    assert(!coversDisplay(GetDesktopWindow(),primary));
    if(!placement.geometry()){
        puts("SKIP: visible Windows taskbar unavailable, geometry tests passed");
        return;
    }

    paused=false;
    const RECT screen=placement.screen;
    RECT normal=screen;normal.bottom-=80;
    HWND app=fixture(normal), strip=fixture({0,0,1,1});
    const auto topmost=[](HWND w) {return (GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0;};
    placement.place(strip,true,app);
    assert(IsWindowVisible(strip) && placement.visible && topmost(strip));
    summaryWindow=fixture({0,0,10,10});
    SetWindowPos(summaryWindow,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOMOVE);
    SetWindowPos(app,nullptr,screen.left,screen.top,screen.right-screen.left,screen.bottom-screen.top,
                 SWP_NOACTIVATE|SWP_NOZORDER);
    assert(coversDisplay(app,screen));
    placement.place(strip,false,app);
    assert(!IsWindowVisible(strip) && !topmost(strip));
    assert(!IsWindowVisible(summaryWindow) && !topmost(summaryWindow));
    placement.place(strip,true,app);
    assert(!IsWindowVisible(strip));
    placement.place(strip,false,nullptr);
    assert(!IsWindowVisible(strip));

    RECT other{};
    EnumDisplayMonitors(nullptr,nullptr,otherDisplay,reinterpret_cast<LPARAM>(&other));
    HWND secondary=nullptr;
    if(!IsRectEmpty(&other)){
        secondary=fixture(other);
        placement.place(strip,false,secondary);
        assert(!IsWindowVisible(strip));
    }
    ShowWindow(app,SW_HIDE);
    assert(!coversDisplay(app,screen));
    placement.place(strip,false,secondary);
    assert(IsWindowVisible(strip) && placement.visible && topmost(strip));
    if(secondary){
        assert(!coversDisplay(secondary,screen));
        DestroyWindow(secondary);
        puts("PASS: fullscreen on a second display leaves the primary meter available");
    }
    ShowWindow(app,SW_SHOWNOACTIVATE);
    placement.place(strip,true,app);
    assert(!IsWindowVisible(strip));
    SetWindowPos(app,nullptr,normal.left,normal.top,normal.right-normal.left,normal.bottom-normal.top,
                 SWP_NOACTIVATE|SWP_NOZORDER);
    placement.place(strip,false,app);
    assert(IsWindowVisible(strip) && !IsWindowVisible(summaryWindow));
    paused=true;
    placement.conceal(strip);
    DestroyWindow(summaryWindow);summaryWindow=nullptr;
    DestroyWindow(strip);DestroyWindow(app);
    puts("PASS: borderless fullscreen, transient focus, forced layout, hover dismissal, hide and restore");
}

int main(){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    _set_error_mode(_OUT_TO_STDERR);
    testFullscreen();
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
