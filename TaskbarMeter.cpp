// Taskbar Meter | a small, per-user Win32 taskbar overlay.
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include "Metrics.h"
#include "Fullscreen.h"
#pragma comment(lib, "iphlpapi.lib")
#include <windowsx.h>
#include <wtsapi32.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <commctrl.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <map>
#include <string>
#include <vector>
#include <array>
#include <string_view>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "pdh.lib")
#pragma comment(lib, "wtsapi32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comctl32.lib")

using namespace std;
using namespace meter;
constexpr wchar_t kClass[] = L"TaskbarMeter_2D7F6AF1";
constexpr wchar_t kKey[] = L"Software\\TaskbarMeter";
constexpr wchar_t kStartup[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kName[] = L"Taskbar Meter";
constexpr UINT_PTR kTick = 1;
constexpr int Refresh = 1000;
constexpr wchar_t labels[Slots][4] = {L"CPU", L"RAM", L"GPU", L"C:", L"D:", L"E:"};

int percent(double n) { return isfinite(n) ? int(clamp(n,0.,100.)+.5) : -1; }
Tick ticks(FILETIME t) { return (Tick(t.dwHighDateTime)<<32) | t.dwLowDateTime; }
DWORD setting(const wchar_t *key, const wchar_t *value, DWORD fallback) {
    DWORD n=0, bytes=sizeof(n);
    return RegGetValueW(HKEY_CURRENT_USER,key,value,RRF_RT_REG_DWORD,nullptr,&n,&bytes)==ERROR_SUCCESS ? n : fallback;
}
void save(const wchar_t *key,DWORD n) {
    RegSetKeyValueW(HKEY_CURRENT_USER,kKey,key,REG_DWORD,&n,sizeof(n));
}
wstring executable() {
    wchar_t path[32768];
    DWORD count=GetModuleFileNameW(nullptr,path,DWORD(size(path)));
    return count && count<size(path) ? wstring(path,count) : L"";
}
wstring startupCommand() { return L"\"" + executable() + L"\""; }
bool startsWithWindows() {
    wchar_t s[32768]={}; DWORD len=sizeof(s);
    return RegGetValueW(HKEY_CURRENT_USER,kStartup,kName,RRF_RT_REG_SZ,nullptr,s,&len)==ERROR_SUCCESS &&
           _wcsicmp(s,startupCommand().c_str())==0;
}
bool setStartup(bool enabled) {
    if (!enabled) return !startsWithWindows() || RegDeleteKeyValueW(HKEY_CURRENT_USER,kStartup,kName)==ERROR_SUCCESS;
    auto command=startupCommand();
    return RegSetKeyValueW(HKEY_CURRENT_USER,kStartup,kName,REG_SZ,command.c_str(),DWORD((command.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
}

// Retain PDH handles and the backing buffers. Wildcard queries follow newly opened apps.
struct Counter {
    PDH_HCOUNTER h=nullptr;
    vector<BYTE> data;
    bool add(PDH_HQUERY q, const wchar_t *path) {
        h=nullptr;
        return PdhAddEnglishCounterW(q,path,0,&h)==ERROR_SUCCESS;
    }
    template<typename F> bool each(F consume) {
        if(!h) return false;
        DWORD length=DWORD(data.size()), count=0;
        auto fetch=[&]() {return PdhGetFormattedCounterArrayW(h, PDH_FMT_DOUBLE|PDH_FMT_NOCAP100, &length,&count,
                data.empty()?nullptr:reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(data.data()));};
        auto code=fetch();
        if(code==PDH_MORE_DATA && length < 32u*1024*1024) {
            data.resize(size_t(length)+16384); length=DWORD(data.size()); code=fetch();
        }
        if(code!=ERROR_SUCCESS) return false;
        auto rows=reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(data.data());
        bool ok=false;
        for(DWORD i=0;i<count;i++) {
            const auto &v=rows[i].FmtValue;
            if(rows[i].szName && (v.CStatus==PDH_CSTATUS_VALID_DATA || v.CStatus==PDH_CSTATUS_NEW_DATA) && isfinite(v.doubleValue)){
                consume(rows[i].szName,v.doubleValue);
                ok=true;
            }
        }
        return ok;
    }
};

Traffic traffic;
Rates rates;
History history;

Rates sampleNetwork(Tick now) {
    MIB_IF_TABLE2 *table=nullptr;
    // The normal view includes traffic reported by drivers above the raw miniport.
    if(GetIfTable2(&table)!=NO_ERROR || !table){
        traffic=Traffic{};
        return {};
    }
    Interfaces links;
    for(ULONG i=0;i<table->NumEntries;++i){
        const MIB_IF_ROW2 &r=table->Table[i];
        // Only count active physical links. Ignore filters, VPN and virtual
        // adapters to avoid counting a transfer once in WSL and again on Wi-Fi.
        if(r.OperStatus!=IfOperStatusUp || !r.InterfaceAndOperStatusFlags.HardwareInterface ||
           r.InterfaceAndOperStatusFlags.FilterInterface || r.Type==IF_TYPE_SOFTWARE_LOOPBACK ||
           r.Type==IF_TYPE_TUNNEL)continue;
        links[r.InterfaceLuid.Value]={r.InOctets,r.OutOctets};
    }
    FreeMibTable(table);
    return traffic.measure(now,move(links));
}

struct Sampler {
    Tick prevIdle=0,prevSum=0, nextSlow=0, retry=0;
    PDH_HQUERY query=nullptr;
    Counter gpu,disk;
    Readings values{-1,-1,-1,-1,-1,-1};
    void fast() {
        FILETIME idle,kernel,user;
        values[0]=-1;
        if(GetSystemTimes(&idle,&kernel,&user)){
            Tick i=ticks(idle),s=ticks(kernel)+ticks(user);
            if(prevSum && s>prevSum && i>=prevIdle)
                values[0]=percent(100.*(1.-double(i-prevIdle)/double(s-prevSum)));
            prevIdle=i; prevSum=s;
        }
        MEMORYSTATUSEX m{}; m.dwLength=sizeof(m);
        values[1]=GlobalMemoryStatusEx(&m) && m.ullTotalPhys ?
            percent(100.*(1.-double(m.ullAvailPhys)/double(m.ullTotalPhys))) : -1;
    }
    void close() {
        if(query) PdhCloseQuery(query);
        query=nullptr; disk.h=gpu.h=nullptr;
    }
    ~Sampler(){close();}
    void prime() {
        close(); values.fill(-1); prevSum=0; fast();
        if(PdhOpenQueryW(nullptr,0,&query)==ERROR_SUCCESS) {
            gpu.add(query,L"\\GPU Engine(*)\\Utilization Percentage");
            disk.add(query,L"\\PhysicalDisk(*)\\% Idle Time");
            PdhCollectQueryData(query);
        }
        auto now=GetTickCount64(); nextSlow=now+1950; retry=now+60000;
    }
    void update() {
        fast();
        auto now=GetTickCount64(); if(now<nextSlow) return;
        nextSlow=now+1950;
        fill(values.begin()+2,values.end(),-1);
        if(query && PdhCollectQueryData(query)==ERROR_SUCCESS) {
            // Group process counters by adapter, physical GPU and engine. Display busiest engine.
            // Key views are valid only until the next GPU sample.
            map<wstring_view,double> total;
            bool any=false;
            gpu.each([&](const wchar_t *name,double value){
                auto key=wcsstr(name,L"luid_"); if(!key) return;
                any=true;
                if(value>0.) total[key]+=value;
            });
            if(any){
                double peak=0;
                for(const auto &p:total) peak=max(peak,p.second);
                values[2]=percent(peak);
            }
            // PhysicalDisk instance names include the current letters, e.g. "2 C:".
            // % idle time covers intervals with no read or write in progress.
            disk.each([&](const wchar_t *name,double idle){
                for(auto p=name;*p;p++){
                    if(p[1]!=L':')continue;
                    auto letter=towupper(*p);
                    if(letter>=L'C' && letter<=L'E') {
                        auto &slot=values[3+letter-L'C'];slot=max(slot,percent(100.-idle));
                    }
                }
            });
        }
        if(now>=retry && (values[2]<0 || (values[3]<0 && values[4]<0 && values[5]<0))) prime();
    }
} sampler;

int scale(int n,UINT dpi){return MulDiv(n,int(dpi),96);}
COLORREF rgb(int r,int g,int b){return RGB(r,g,b);}
struct Panel {
    HDC mem=nullptr;
    HBITMAP image=nullptr;
    HGDIOBJ prior=nullptr;
    HFONT label=nullptr,number=nullptr,compact=nullptr;
    int width=0,height=0;
    UINT dpi=96;
    bool light=false;
    int px(int n) const {return scale(n,dpi);}
    void clear(){
        if(mem){SelectObject(mem,prior);DeleteObject(image);DeleteDC(mem);mem=nullptr;}
        if(label)DeleteObject(label);
        if(number)DeleteObject(number);
        if(compact)DeleteObject(compact);
        label=number=compact=nullptr;
    }
    ~Panel(){clear();}
    HFONT font(int h,int weight){
        return CreateFontW(-h,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
    }
    void resize(int w,int h,UINT d){
        clear(); width=w;height=h;dpi=d;
        mem=CreateCompatibleDC(nullptr);
        BITMAPINFO bi{}; auto &head=bi.bmiHeader;
        head.biSize=sizeof(head);head.biWidth=w;head.biHeight=-h;head.biPlanes=1;
        head.biBitCount=32;head.biCompression=BI_RGB;
        void *bits=nullptr;
        image=CreateDIBSection(mem,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
        prior=SelectObject(mem,image);SetBkMode(mem,TRANSPARENT);
        label=font(min(px(h>px(80)?12:10),height*31/100),FW_SEMIBOLD);
        compact=font(min(px(12),height*40/100),FW_SEMIBOLD);
        number=font(min(px(h>px(80)?14:13),height*40/100),FW_SEMIBOLD);
    }
    void fillRect(int x,int y,int w,int h,COLORREF color){
        if(w<=0||h<=0)return;
        RECT r={x,y,x+w,y+h};SetDCBrushColor(mem,color);
        FillRect(mem,&r,(HBRUSH)GetStockObject(DC_BRUSH));
    }
    COLORREF bg() const {return light?rgb(247,249,253):rgb(23,27,36);}
    COLORREF fg() const {return light?rgb(19,32,49):rgb(245,248,254);}
    COLORREF muted() const {return light?rgb(73,87,110):rgb(176,189,210);}
    COLORREF line() const {return light?rgb(213,221,233):rgb(53,63,81);}
    COLORREF accent(int i) const {
        if(i==6) return light?rgb(0,100,181):rgb(110,193,255);
        if(i==7) return light?rgb(163,65,20):rgb(255,166,110);
        return i<3 ? (light?rgb(0,115,96):rgb(92,224,190))
                   : (light?rgb(93,65,185):rgb(183,161,255));
    }
    COLORREF level(int value) const {
        if(value>=80)return light?rgb(179,30,63):rgb(255,121,144);
        if(value>=60)return light?rgb(141,83,0):rgb(255,202,96);
        return value<0?muted():fg();
    }
    void text(const wstring &s,int x,int y,int w,int h,HFONT f,COLORREF color,UINT align=DT_LEFT){
        RECT r={x,y,x+w,y+h}; SetTextColor(mem,color);
        auto old=SelectObject(mem,f);
        DrawTextW(mem,s.c_str(),-1,&r,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|align);
        SelectObject(mem,old);
    }
    void arrow(int x,int y,bool down,COLORREF color){
        const int sign=down?1:-1;
        auto pen=CreatePen(PS_SOLID,max(2,px(2)),color);
        auto old=SelectObject(mem,pen);
        POINT p[]={{x-px(4),y},{x,y+sign*px(4)},{x+px(4),y}};
        Polyline(mem,p,3);
        MoveToEx(mem,x,y-sign*px(5),nullptr);
        LineTo(mem,x,y+sign*px(4));
        SelectObject(mem,old);DeleteObject(pen);
    }
    void draw(const Readings &v,Rates speed){
        if(!mem)return;
        fillRect(0,0,width,height,bg());
        const int gutter=px(7),split=width-px(81);
        const int rowH=(height-px(2))/2;
        for(int row=0;row<2;row++){
            int y=px(1)+row*rowH;
            for(int col=0;col<3;++col){
                const int i=row*3+col;
                int x=gutter+(split-gutter)*col/3;
                int end=gutter+(split-gutter)*(col+1)/3-px(6);
                text(labels[i],x,y,px(22),rowH,label,accent(i));
                text(metricText(i,v[i]),x+px(22),y,end-x-px(22),rowH,v[i]==100?compact:number,level(v[i]),DT_RIGHT);
            }
            arrow(split+px(9),y+rowH/2,row==0,accent(6+row));
            text(rateText(row?speed.up:speed.down),split+px(16),y,width-split-px(20),rowH,
                compact,fg(),DT_RIGHT);
        }
        fillRect(split,px(5),px(1),height-px(10),line());
    }
    void sparkline(int i,const History &hist,const Summary &sum,int x,int y,int w,int h){
        fillRect(x,y+h,w,px(1),line());
        if(sum.start==sum.end || sum.peak[i]<0)return;
        const double maxVal=i<Slots?100.:max(1.,sum.peak[i]);
        HPEN pen=CreatePen(PS_SOLID,max(1,px(1)),accent(i));
        auto old=SelectObject(mem,pen);
        bool connected=false;
        for(const auto &s:hist.samples){
            double value=s.values[i]; if(value<0){connected=false;continue;}
            int left=x+int(double(max(sum.start,s.begin)-sum.start)*w/double(sum.end-sum.start));
            int right=x+int(double(s.end-sum.start)*w/double(sum.end-sum.start));
            int top=y+h-int(value*h/maxVal+.5);
            if(!connected)MoveToEx(mem,left,top,nullptr);
            LineTo(mem,right,top);connected=true;
        }
        SelectObject(mem,old);DeleteObject(pen);
    }
    void drawCard(const History &hist){
        if(!mem)return;
        const Summary sum=hist.summarize();
        fillRect(0,0,width,height,bg());
        // A small smiling meter next to the time range.
        const auto ink=accent(0);
        fillRect(px(14),px(13),px(18),px(15),ink);
        fillRect(px(18),px(16),px(2),px(4),bg());
        fillRect(px(26),px(16),px(2),px(4),bg());
        fillRect(px(19),px(22),px(2),px(2),bg());
        fillRect(px(25),px(22),px(2),px(2),bg());
        fillRect(px(21),px(24),px(4),px(1),bg());
        text(L"Taskbar Meter",px(40),px(7),px(155),px(26),number,fg());
        auto seconds=(sum.end-sum.start+500)/1000;
        wstring time=seconds?L"Last "+to_wstring(seconds)+(seconds==1?L" second":L" seconds"):L"Warming up";
        text(time,px(190),px(7),width-px(204),px(26),label,muted(),DT_RIGHT);
        fillRect(px(14),px(39),width-px(28),px(1),line());
        text(L"Activity",px(14),px(43),px(86),px(20),label,muted());
        text(L"Trend",px(100),px(43),px(80),px(20),label,muted());
        text(L"Average",px(187),px(43),px(74),px(20),label,muted(),DT_RIGHT);
        text(L"Peak",px(270),px(43),px(74),px(20),label,muted(),DT_RIGHT);
        constexpr const wchar_t *names[]={L"CPU",L"RAM",L"GPU",L"C:   Disk",L"D:   Disk",L"E:   Disk",L"Download",L"Upload"};
        for(int i=0;i<Metrics;i++){
            int top=px(65+i*26+(i>=3?8:0)+(i>=6?8:0));
            if(i==3||i==6)fillRect(px(14),top-px(4),width-px(28),px(1),line());
            text(names[i],px(14),top,px(85),px(26),number,accent(i));
            sparkline(i,hist,sum,px(100),top+px(6),px(81),px(14));
            text(metricText(i,sum.mean[i]),px(187),top,px(74),px(26),number,fg(),DT_RIGHT);
            text(metricText(i,sum.peak[i]),px(270),top,px(74),px(26),number,fg(),DT_RIGHT);
        }
        fillRect(px(14),px(295),width-px(28),px(1),line());
        text(L"Drag to move     \u00b7     Right-click for options",0,px(296),width,px(30),label,muted(),DT_CENTER);
    }
    void paint(HDC dst){if(mem)BitBlt(dst,0,0,width,height,mem,0,0,SRCCOPY);}
} panel;

bool locked=false, dragging=false, menuOpen=false, paused=true;
HWND summaryWindow=nullptr;
DisplayEvents displayEvents;
void stopTracking(HWND wnd);

void lowerAndHide(HWND window) {
    if(!window)return;
    SetWindowPos(window,HWND_BOTTOM,0,0,0,0,SWP_HIDEWINDOW|SWP_NOACTIVATE|
        SWP_NOSIZE|SWP_NOMOVE|SWP_NOOWNERZORDER);
}

struct Placement {
    FullscreenGuard fullscreen;
    HMONITOR monitor=nullptr;
    RECT screen{};
    HWND tray=nullptr;
    RECT bar{}, area{};
    int x=0,y=0,w=0,h=0,left=0,right=0;
    UINT dpi=96;
    // -1 = auto. Otherwise the saved position is a fraction of the available range.
    int pos=-1;
    bool visible=false, centered=true;
    void prefs(){
        centered=setting(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",L"TaskbarAl",1)!=0;
        auto saved=setting(kKey,L"Position",10001);
        pos=saved>10000?-1:int(saved);
        panel.light=setting(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",L"SystemUsesLightTheme",0)!=0;
    }
    bool geometry(){
        tray=FindWindowW(L"Shell_TrayWnd",nullptr);
        if(!tray || !IsWindowVisible(tray) || !GetWindowRect(tray,&bar))return false;
        dpi=GetDpiForWindow(tray); if(!dpi)dpi=96;
        auto px=[&](int n){return scale(n,dpi);};
        MONITORINFO mi{};mi.cbSize=sizeof(mi);
        monitor=MonitorFromWindow(tray,MONITOR_DEFAULTTOPRIMARY);
        if(!GetMonitorInfoW(monitor,&mi))return false;
        screen=mi.rcMonitor;
        if(!IntersectRect(&area,&bar,&mi.rcMonitor))return false;
        if(area.bottom-area.top<px(26) || area.right-area.left<px(320))return false;
        RECT notify={};
        HWND icons=FindWindowExW(tray,nullptr,L"TrayNotifyWnd",nullptr);
        int end=area.right-px(245);
        if(icons && GetWindowRect(icons,&notify) && notify.left>area.left+px(320) && notify.left<area.right)end=notify.left;
        h=min(px(40),int(area.bottom-area.top)-px(4));
        w=min(px(276),int(end-area.left)-2*px(8));
        if(w<px(276))return false;
        left=area.left+px(8);right=max(left,end-px(8)-w);
        x=pos<0?(centered?left:right):left+MulDiv(right-left,pos,10000);
        y=area.top+(int(area.bottom-area.top)-h)/2;
        return true;
    }
    void conceal(HWND wnd){
        if(!visible && !IsWindowVisible(wnd))return;
        visible=false;
        if(menuOpen)EndMenu();
        if(GetCapture()==wnd)ReleaseCapture();
        dragging=false;
        stopTracking(wnd);
        lowerAndHide(summaryWindow);
        lowerAndHide(wnd);
    }
    void place(HWND wnd,bool force,HWND foreground=GetForegroundWindow()){
        if(paused || !geometry() || fullscreen.blocked(foreground,monitor,screen)){
            conceal(wnd);
            return;
        }
        if(dragging || menuOpen)return;
        force=force || !visible;
        bool resized=w!=panel.width||h!=panel.height||dpi!=panel.dpi;
        if(resized){
            panel.resize(w,h,dpi);
            int curve=scale(18,dpi);
            HRGN region=CreateRoundRectRgn(0,0,w+1,h+1,curve,curve);
            if(!SetWindowRgn(wnd,region,FALSE))DeleteObject(region);
        }
        RECT r{}; GetWindowRect(wnd,&r);
        HWND top=WindowFromPoint({x+w/2,y+h/2});
        bool behind=top && GetAncestor(top,GA_ROOT)==tray;
        if(IsIconic(wnd))ShowWindow(wnd,SW_SHOWNOACTIVATE);
        if(force || resized || !visible || !IsWindowVisible(wnd) || r.left!=x || r.top!=y || behind){
            SetWindowPos(wnd,HWND_TOPMOST,x,y,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOOWNERZORDER);
            visible=true;
        }
        if(force||resized) {panel.draw(sampler.values,rates);InvalidateRect(wnd,nullptr,FALSE);}
    }
} placement;
int grip=0;
UINT taskbarCreated=0;
constexpr wchar_t kCard[] = L"TaskbarMeter_Summary_2D7F6AF1";
Panel card;
bool tracking=false;

LRESULT CALLBACK cardProcedure(HWND wnd,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
    case WM_NCHITTEST:return HTTRANSPARENT;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};auto dc=BeginPaint(wnd,&ps);card.paint(dc);EndPaint(wnd,&ps);return 0;}
    }
    return DefWindowProcW(wnd,msg,wp,lp);
}
void hideSummary(){
    if(summaryWindow && IsWindowVisible(summaryWindow))ShowWindow(summaryWindow,SW_HIDE);
}
void showSummary(HWND wnd){
    if(paused||dragging||menuOpen||!placement.visible||!IsWindowVisible(wnd))return;
    if(placement.fullscreen.blocked(GetForegroundWindow(),placement.monitor,placement.screen)){
        placement.conceal(wnd);
        return;
    }
    if(!summaryWindow){
        summaryWindow=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT,
            kCard,L"Taskbar Meter | Last minute",WS_POPUP,0,0,0,0,wnd,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!summaryWindow)return;
    }
    const UINT dpi=placement.dpi;
    auto px=[&](int n){return scale(n,dpi);};
    if(card.width==0||card.dpi!=dpi){
        card.resize(px(358),px(326),dpi);
        HRGN shape=CreateRoundRectRgn(0,0,card.width+1,card.height+1,px(24),px(24));
        if(!SetWindowRgn(summaryWindow,shape,FALSE))DeleteObject(shape);
    }
    card.light=panel.light;
    card.drawCard(history);
    MONITORINFO mi{};mi.cbSize=sizeof(mi);
    if(!GetMonitorInfoW(MonitorFromWindow(wnd,MONITOR_DEFAULTTOPRIMARY),&mi))return;
    RECT r{}; GetWindowRect(wnd,&r);
    int left=mi.rcWork.left+px(8),right=mi.rcWork.right-px(8)-card.width;
    int x=clamp(int(r.left+r.right-card.width)/2,left,max(left,right));
    int y=placement.area.top-card.height-px(6);
    if(y<mi.rcWork.top)y=placement.area.bottom+px(6);
    SetWindowPos(summaryWindow,HWND_TOPMOST,x,y,card.width,card.height,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    InvalidateRect(summaryWindow,nullptr,FALSE);
}
void startTracking(HWND wnd) {
    if(tracking)return;
    TRACKMOUSEEVENT event{sizeof(event),TME_HOVER|TME_LEAVE,wnd,280};
    tracking=TrackMouseEvent(&event)!=FALSE;
}
void stopTracking(HWND wnd){
    TRACKMOUSEEVENT event{sizeof(event),TME_CANCEL|TME_HOVER|TME_LEAVE,wnd,0};
    TrackMouseEvent(&event); tracking=false;hideSummary();
}
void refresh(HWND wnd) {
    wstring title=kName;
    for(int i=0;i<Slots;++i){
        title+=L"  ";title+=labels[i];title+=L" ";
        if(sampler.values[i]<0)title+=L"-";
        else{title+=to_wstring(sampler.values[i]);title+=L"%";}
    }
    title+=L"  Down "+rateText(rates.down)+L"  Up "+rateText(rates.up);
    replace(title.begin(),title.end(),L'\u2013',L'-');
    SetWindowTextW(wnd,title.c_str());
    if(placement.visible){panel.draw(sampler.values,rates);InvalidateRect(wnd,nullptr,FALSE);}
}
void position(HWND wnd,int p){
    placement.pos=p;
    save(L"Position",p<0?10001:DWORD(p));
    placement.place(wnd,true);
}
void popup(HWND wnd,POINT pt){
    if(!placement.visible || paused || placement.fullscreen.blocked(GetForegroundWindow(),placement.monitor,placement.screen))return;
    HMENU menu=CreatePopupMenu();
    if(!menu)return;
    menuOpen=true;
    stopTracking(wnd);
    auto mark=[](bool v){return UINT(MF_STRING|(v?MF_CHECKED:MF_UNCHECKED));};
    AppendMenuW(menu,MF_STRING|MF_DISABLED,0,kName);
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,mark(placement.pos<0),1,L"Automatic position");
    AppendMenuW(menu,mark(placement.pos==0),2,L"Left edge");
    AppendMenuW(menu,mark(placement.pos==10000),3,L"Near system tray");
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,mark(startsWithWindows()),4,L"Start at sign-in");
    AppendMenuW(menu,MF_STRING,5,L"Exit");
    SetForegroundWindow(wnd);
    auto choice=TrackPopupMenuEx(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON|TPM_BOTTOMALIGN,
        pt.x,pt.y,wnd,nullptr);
    DestroyMenu(menu);menuOpen=false;
    PostMessageW(wnd,WM_NULL,0,0);
    switch(choice){
        case 1:position(wnd,-1);break;
        case 2:position(wnd,0);break;
        case 3:position(wnd,10000);break;
        case 4:if(!setStartup(!startsWithWindows()))MessageBoxW(wnd,L"Windows could not update your sign-in setting.",kName,MB_OK|MB_ICONWARNING);break;
        case 5:PostMessageW(wnd,WM_CLOSE,0,0);break;
    }
}
void pauseMeter(HWND wnd){
    paused=true;displayEvents.stop();KillTimer(wnd,kTick);
    placement.conceal(wnd);sampler.close();
}
void resumeMeter(HWND wnd){
    if(locked)return;
    if(paused)displayEvents.start(wnd);
    paused=false;
    sampler.prime();
    const Tick now=GetTickCount64();
    history.reset(now);traffic=Traffic{};rates=sampleNetwork(now);
    placement.prefs();placement.place(wnd,true);refresh(wnd);
    SetTimer(wnd,kTick,Refresh,nullptr);
}
LRESULT CALLBACK procedure(HWND wnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(taskbarCreated!=0 && msg==taskbarCreated){
        if(!paused){placement.prefs();placement.place(wnd,true);}
        return 0;
    }
    switch(msg){
    case DisplayEvents::check:
        if(!paused){
            displayEvents.dispatch();
            placement.place(wnd,false);
        }
        return 0;
    case WM_TIMER:
        if(wp==kTick && !paused){
            placement.place(wnd,false);
            const auto prev=sampler.values;
            const auto oldRates=rates;
            sampler.update();
            auto now=GetTickCount64();
            rates=sampleNetwork(now);
            history.push(now,sampler.values,rates);
            if(prev!=sampler.values || rates!=oldRates)refresh(wnd);
            if(summaryWindow && IsWindowVisible(summaryWindow)){
                POINT pt{};GetCursorPos(&pt);
                if(WindowFromPoint(pt)!=wnd)stopTracking(wnd);
                else showSummary(wnd);
            }
        }
        return 0;
    case WM_WTSSESSION_CHANGE:
        if(wp==WTS_SESSION_LOCK || wp==WTS_CONSOLE_DISCONNECT || wp==WTS_REMOTE_DISCONNECT){
            locked=true;pauseMeter(wnd);
        }else if(wp==WTS_SESSION_UNLOCK || wp==WTS_CONSOLE_CONNECT || wp==WTS_REMOTE_CONNECT){
            locked=false;resumeMeter(wnd);
        }
        return 0;
    case WM_POWERBROADCAST:
        if(wp==PBT_APMSUSPEND)pauseMeter(wnd);
        if(wp==PBT_APMRESUMEAUTOMATIC)resumeMeter(wnd);
        return TRUE;
    case WM_SYSCOLORCHANGE:case WM_DISPLAYCHANGE:case WM_SETTINGCHANGE:case WM_THEMECHANGED:
        if(!paused){placement.prefs();placement.place(wnd,true);}
        return 0;
    case WM_DPICHANGED: return 0; // Follow the taskbar monitor on the next timer tick.
    case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
    case WM_LBUTTONDOWN:
        if(!placement.visible)return 0;
        stopTracking(wnd);
        grip=GET_X_LPARAM(lp);dragging=true;SetCapture(wnd);return 0;
    case WM_MOUSEHOVER:showSummary(wnd);return 0;
    case WM_MOUSELEAVE:tracking=false;hideSummary();return 0;
    case WM_MOUSEMOVE:
        if(!placement.visible)return 0;
        if(!dragging && !menuOpen)startTracking(wnd);
        if(dragging && GetCapture()==wnd){
            POINT cursor{};GetCursorPos(&cursor);
            int nx=clamp(int(cursor.x)-grip,placement.left,placement.right);
            SetWindowPos(wnd,nullptr,nx,placement.y,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER);
        }
        return 0;
    case WM_LBUTTONUP:
        if(dragging){
            dragging=false;ReleaseCapture();RECT r{};GetWindowRect(wnd,&r);
            if(r.left!=placement.x)position(wnd,MulDiv(r.left-placement.left,10000,max(1,placement.right-placement.left)));
        }
        return 0;
    case WM_CAPTURECHANGED:dragging=false;return 0;
    case WM_RBUTTONUP:{
        POINT pt{};GetCursorPos(&pt);popup(wnd,pt);return 0;}
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};HDC dc=BeginPaint(wnd,&ps);panel.paint(dc);EndPaint(wnd,&ps);return 0;}
    case WM_PRINTCLIENT:panel.paint((HDC)wp);return 0;
    case WM_DESTROY:
        displayEvents.stop();KillTimer(wnd,kTick);WTSUnRegisterSessionNotification(wnd);PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(wnd,msg,wp,lp);
}

// This diagnostic reads only the meter's state and taskbar geometry. No logging in normal use.
int status(HWND wnd) {
    if(!wnd){puts("Not running");return 1;}
    RECT r{};GetWindowRect(wnd,&r);wchar_t title[512]={};GetWindowTextW(wnd,title,int(size(title)));
    DWORD pid=0;GetWindowThreadProcessId(wnd,&pid);
    placement.prefs();placement.geometry();auto &b=placement.bar;
    DWORD cloaked=0;DwmGetWindowAttribute(wnd,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));
    int hits=0;
    for(int i=0;i<Metrics;i++){
        int col=i>=Slots?3:i%3;
        int row=i>=Slots?i-6:i/3;
        POINT pt{r.left+MulDiv(r.right-r.left,2*col+1,8),r.top+MulDiv(r.bottom-r.top,2*row+1,4)};
        hits+=WindowFromPoint(pt)==wnd;
    }
    printf("%ls\nPID %lu, visible %d, cloaked %lu, topmost %d, exposed %d/8, startup %d\n",title,pid,
        IsWindowVisible(wnd),cloaked,int((GetWindowLongPtrW(wnd,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0),hits,startsWithWindows());
    printf("Taskbar %ld,%ld to %ld,%ld. Widget %ld,%ld to %ld,%ld. DPI %u. Centered %d.\n",
        b.left,b.top,b.right,b.bottom,r.left,r.top,r.right,r.bottom,placement.dpi,placement.centered);
    return 0;
}
int WINAPI wWinMain(HINSTANCE hi,HINSTANCE,LPWSTR args,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HWND prior=FindWindowW(kClass,nullptr);
    if(!wcscmp(args,L"--status"))return status(prior);
    if(!wcscmp(args,L"--quit")){ if(prior)PostMessageW(prior,WM_CLOSE,0,0);return 0;}
    if(!wcscmp(args,L"--enable-startup"))return setStartup(true)?0:1;
    if(!wcscmp(args,L"--disable-startup"))return setStartup(false)?0:1;
    HANDLE guard=CreateMutexW(nullptr,FALSE,L"Local\\TaskbarMeter_2D7F6AF1");
    if(!guard||GetLastError()==ERROR_ALREADY_EXISTS||prior){if(guard)CloseHandle(guard);return 0;}
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_WIN95_CLASSES}; InitCommonControlsEx(&controls);
    WNDCLASSW wc{};wc.lpfnWndProc=procedure;wc.hInstance=hi;wc.lpszClassName=kClass;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if(!RegisterClassW(&wc))return 2;
    wc.lpfnWndProc=cardProcedure;wc.lpszClassName=kCard;
    if(!RegisterClassW(&wc))return 2;
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    HWND wnd=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,kClass,kName,
        WS_POPUP,0,0,0,0,nullptr,nullptr,hi,nullptr);
    if(!wnd)return 3;
    WTSRegisterSessionNotification(wnd,NOTIFY_FOR_THIS_SESSION);
    resumeMeter(wnd);
    MSG msg{};
    while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    CloseHandle(guard);return 0;
}
