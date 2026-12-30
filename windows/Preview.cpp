#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define UNICODE
#define _UNICODE
#define AIR_PREVIEW
#include <windows.h>
#include <windowsx.h>
#include <initguid.h>
#include <shellapi.h>
#include "Phone.h"
#include "PreviewGpu.h"
void* operator new(size_t n){return HeapAlloc(GetProcessHeap(),HEAP_GENERATE_EXCEPTIONS,n);}
void operator delete(void* p) noexcept {if(p)HeapFree(GetProcessHeap(),0,p);}
static int compare(const void* x,const void* y){auto a=*(const LONGLONG*)x,b=*(const LONGLONG*)y;return (a>b)-(a<b);}
static HWND window,video;
static HANDLE stopEvent,streamThread,controlsThread,actions;
static volatile LONG profile,revision,paused,closing;
static volatile LONG median10,p9510,below10,n10,statsVersion;
static void resetStats(){InterlockedIncrement(&statsVersion);n10=0;}
static volatile LONG online,rate,latency,measured,hardware,exposure,front,command,focusOK;
static const wchar_t* profiles[]={L"fast",L"balanced",L"quality"};
static bool useChinese(){
    wchar_t language[16]={};DWORD size=sizeof(language);
    if(!RegGetValueW(HKEY_CURRENT_USER,L"Software\\AirLens",L"Language",RRF_RT_REG_SZ,nullptr,language,&size)){
        if(!wcscmp(language,L"en"))return false;
        if(!wcscmp(language,L"zh-CN"))return true;
    }
    return PRIMARYLANGID(GetUserDefaultUILanguage())==LANG_CHINESE;
}
static const bool chinese=useChinese();
static const wchar_t* L10n(const wchar_t* zh,const wchar_t* en){
    return chinese?zh:en;
}
static const wchar_t* modesUI[]={L10n(L"极速",L"Fast"),L10n(L"均衡",L"Balanced"),L10n(L"画质优先",L"Quality")};
static const UINT UPDATE=WM_APP+1,ENDED=WM_APP+2;
static int samples=0;
static bool hidden=false;
static Mode previewMode(){return Mode{1440,1080,30};}
static FILE* report;
static LONGLONG timebase,rtt;
static bool calibrate(Phone &p){
    rtt=MAXLONGLONG;
    for(int i=0;i<12&&!closing;i++){
        BYTE clock[64]={};LONGLONG a=us();
        if(!p.fetch(L"/clock",clock,63))return false;
        LONGLONG b=us();a=b-(MFGetSystemTime()-p.exchangeStart)/10;LONGLONG server=atoll((char*)clock);
        if(server<=0)return false;
        if(b-a<rtt){rtt=b-a;timebase=(b+a)/2-server;}
    }
    return !closing;
}
static bool busy(Phone &p){
    BYTE response[512]={};
    return !p.fetch(L"/status",response,511)||strncmp((char*)response,"idle ",5)!=0;
}
static bool readSettings(Phone &p){
    BYTE response[128]={};int x,e;
    if(!p.fetch(L"/settings",response,127)||sscanf((char*)response,"%d %d",&x,&e)!=2)return false;
    exposure=e;
    BYTE lens[32]={};if(!p.fetch(L"/lens",lens,31))return false;
    front=!strncmp((char*)lens,"front",5);return true;
}
static const int MAX_FRAMES=3600;
struct Timing {
    struct Entry{UINT id;LONGLONG start,submit;} entries[64]={};
    LONGLONG deltas[5][MAX_FRAMES]={};
    int frames=0,displayed=0,busyCount=0,invalid=0,notVisible=0;
    LONGLONG start=0,end=0,period=0;
    LONGLONG recent[300]={},lastValid=0;
    int writeIndex=0,valid=0;LONG version=-1;
    void summarize(){
        if(valid<10||version!=statsVersion||us()-lastValid>1000000){
            n10=0;
            if(us()-lastValid>1000000){measured=0;valid=writeIndex=0;}
            return;
        }
        LONGLONG v[300];memcpy(v,recent,valid*sizeof(*v));
        qsort(v,valid,sizeof(*v),compare);
        int below=0;while(below<valid&&v[below]<100000)below++;
        median10=(LONG)((v[valid/2]+500)/1000);
        p9510=(LONG)((v[valid*95/100]+500)/1000);
        below10=below;n10=valid;
    }
    UINT last=0;
    HRESULT lastStat=S_OK;
    Timing(){
        DWM_TIMING_INFO info={};info.cbSize=sizeof(info);
        if(SUCCEEDED(DwmGetCompositionTimingInfo(nullptr,&info)))period=info.qpcRefreshPeriod;
        if(!period)period=frequency()/60;
    }
    // Map the presented DXGI ID back to the capture timestamp of that exact frame.
    // SyncQPCTime is the reference vblank. PresentRefreshCount may be different.
    void poll(Renderer &g){
        DXGI_FRAME_STATISTICS st={};
        lastStat=g.swap->GetFrameStatistics(&st);
        if(FAILED(lastStat)||!st.PresentCount||st.PresentCount==last)return;
        last=st.PresentCount;
        auto& e=entries[last%64];
        if(e.id!=last||!e.start)return;
        LONG diff=(LONG)(st.PresentRefreshCount-st.SyncRefreshCount);
        LONGLONG qpc=st.SyncQPCTime.QuadPart+diff*period;
        LONGLONG t=us()+(qpc-ticks())*1000000/frequency();
        if(!st.SyncQPCTime.QuadPart||diff>120||diff< -120||t<e.submit-2000||t>us()+2000){invalid++;return;}
        if(displayed<MAX_FRAMES)deltas[4][displayed++]=t-e.start;
        if(t>e.start&&t-e.start<2000000){
            latency=(LONG)((t-e.start+500)/1000);measured=1;
            if(version!=statsVersion){version=statsVersion;valid=writeIndex=0;}
            recent[writeIndex++%300]=t-e.start;
            if(valid<300)valid++;
            lastValid=us();
        }
    }
    void add(Renderer &g,LONGLONG pts,LONGLONG received,LONGLONG decoded,bool warm){
        if(g.presentResult!=S_OK){notVisible++;return;}
        UINT id=0;
        if(SUCCEEDED(g.swap->GetLastPresentCount(&id)))entries[id%64]={id,warm?0:pts,g.submitted};
        if(!measured&&!warm)latency=(LONG)((g.submitted-pts+500)/1000);
        if(warm||frames>=MAX_FRAMES)return;
        int i=frames++;
        if(!i)start=g.submitted;
        end=g.submitted;
        deltas[0][i]=received-pts;deltas[1][i]=decoded-pts;
        deltas[2][i]=g.submitted-pts;deltas[3][i]=g.complete-pts;

    }
    void save(Renderer &g,Phone &p){
        if(!report)return;
        fprintf(report,"origin=%s\n","phone-timestamp");
        fprintf(report,"profile=%ld frames=%d fps=%.2f gpu=%d rtt=%.2fms refresh=%.2fHz mode=%s\n",
            profile,frames,(frames-1)*1000000./(end-start+1),p.decode->hwOutput,rtt/1000.,frequency()/(double)period,hidden?"hidden":"visible");
        fprintf(report,"readbacks=%d changes=%d busy=%d occluded=%d dxgi=0x%08lx invalid=%d present=0x%08lx\n",
            g.readbacks,g.changes,busyCount,notVisible,(unsigned long)lastStat,invalid,(unsigned long)g.presentResult);
        const char* labels[]={"received","decode_return","present_return","gpu_complete","dxgi_display"};
        for(int k=0;k<5;k++){
            int n=k==4?displayed:frames;if(!n)continue;
            auto v=deltas[k];qsort(v,n,sizeof(*v),compare);
            int under=0;for(int j=0;j<n;j++)under+=v[j]>0&&v[j]<100000;
            fprintf(report,"%s n=%d median=%.2f p95=%.2f min=%.2f max=%.2f ms under100=%d\n",
                labels[k],n,v[n/2]/1e3,v[n*95/100]/1e3,v[0]/1e3,v[n-1]/1e3,under);
        }
        fprintf(report,"rolling=%ld median=%ld p95=%ld below=%ld\n",n10,median10,p9510,below10);
        BYTE status[512]={};p.fetch(L"/status",status,511);
        fprintf(report,"phone=%s\n",status);fflush(report);
    }
};
#ifndef AIR_CENTER
static void state(LONG value){
    if(InterlockedExchange(&online,value)!=value)PostMessageW(window,UPDATE,0,0);
}
static int stream(){
    Phone p;LONG gen=revision;int choice=profile;p.profile=profiles[choice];
    {
        if(!p.connect())return 2;
        if(busy(p))return 3;
        if(!calibrate(p))return 2;
        readSettings(p);
    }
    if(gen!=revision||closing||paused)return 0;
    Renderer render;
    Timing timing;
    Mode m=previewMode();auto pixels=(BYTE*)malloc(m.size());if(!pixels)return 4;
    int received=0,count=0,rc=0;LONGLONG begin=us();
    latency=0;rate=0;measured=0;resetStats();
    while(!closing&&!paused&&gen==revision){
        if(!p.read(m,pixels,stopEvent)){rc=2;break;}
        auto decoded=us(),arrived=decoded-(MFGetSystemTime()-p.received)/10;
        if(closing||gen!=revision||paused)break;
        auto pts=p.decode->outputPts/10+timebase;
        if(!received){
            HRESULT hr=render.init(video,p.decode,samples>0);
            if(FAILED(hr)){
                if(report)fprintf(report,"render init=0x%08lx\n",(unsigned long)hr);
                rc=4;break;
            }
            hardware=p.decode->hwOutput;begin=decoded;
        }
        timing.poll(render);
        received++;
        HRESULT hr=render.draw(p.decode,pixels,samples&&received<=12);
        if(FAILED(hr)){
            if(report)fprintf(report,"draw=0x%08lx\n",(unsigned long)hr);
            rc=4;break;
        }
        if(hr==S_FALSE)timing.busyCount++;
        else timing.add(render,pts,arrived,decoded,received<=15);
        state(1);
        count++;
        if(us()-begin>=1000000){
            timing.summarize();
            rate=(LONG)((count-1)*10000000LL/(us()-begin));begin=us();count=1;
            PostMessageW(window,UPDATE,0,0);
        }
        if(samples&&received>=samples+15){
            Sleep(23);timing.poll(render);timing.summarize();timing.save(render,p);
            samples=0;render.test=false;
            if(hidden)break;
        }
    }
    free(pixels);
    return rc;
}
static DWORD WINAPI runVideo(void*){
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    int rc=0;
    if(SUCCEEDED(MFStartup(MF_VERSION))){
        do{
            if(paused){state(5);WaitForSingleObject(stopEvent,120);continue;}
            state(0);
            rc=stream();
            if(closing||hidden)break;
            state(rc);
            WaitForSingleObject(stopEvent,rc?1500:120);
        }while(!closing);
        MFShutdown();
    }else rc=4;
    if(report){fprintf(report,"exit=%d\n",rc);fflush(report);}
    CoUninitialize();
    PostMessageW(window,ENDED,rc,0);return rc;
}
#include "PreviewUi.h"

int main(int argc,char** argv){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    for(int i=1;i<argc;i++){
        if(!strcmp(argv[i],"--hidden"))hidden=true;
        else if(!strcmp(argv[i],"--quality"))profile=2;
        else if(!strcmp(argv[i],"--balanced"))profile=1;
        else if(!strcmp(argv[i],"--measure")&&i+2<argc){
            samples=atoi(argv[++i]);if(samples<10||samples>MAX_FRAMES)return 8;
            report=fopen(argv[++i],"w");if(!report)return 9;
        }else return 8;
    }
    if(hidden&&!samples)return 8;
    stopEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    actions=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if(!makeWindow())return 5;
    streamThread=CreateThread(nullptr,0,runVideo,nullptr,0,nullptr);
    if(!streamThread)return 6;
    MSG msg;
    while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    closing=1;SetEvent(stopEvent);
    WaitForSingleObject(streamThread,INFINITE);
    if(controlsThread)WaitForSingleObject(controlsThread,INFINITE);
    if(report)fclose(report);
    return (int)msg.wParam;
}


#endif
