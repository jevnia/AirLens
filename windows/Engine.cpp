#define AIR_CENTER
#include "Preview.cpp"
#include "Capture.h"
#define EXPORT extern "C" __declspec(dllexport)
struct Runtime {
    HRESULT init=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    HRESULT mf=MFStartup(MF_VERSION);
    ~Runtime(){if(SUCCEEDED(mf))MFShutdown();if(SUCCEEDED(init))CoUninitialize();}
};
EXPORT HRESULT ParameterCall(int source,int prop,int value,int flags,Parameter* result){
    Runtime rt;
    if((source!=0&&source!=2)||!result||!Parameter::name(prop))return E_INVALIDARG;
    if(source==2)return result->query(prop,value,flags,flags!=0);
    WinControls control;
    CHECKHR(control.open());
    return control.call(prop,value,flags,result);
}
EXPORT int Request(const wchar_t* path,char* result,int length){
    if(!path||length<2)return 0;
    Phone p;
    int n=p.fetch(path,(BYTE*)result,length-1);
    result[n]=0;return n;
}
EXPORT void ResetStats(){resetStats();}
struct Report {
    int frames,fps10,decoded,skipped,p50,p95,count,delay,encode,transport,decode,draw,changes,live;
};
typedef void (__stdcall *Notify)(Report*);
struct Block{BYTE* data=nullptr;~Block(){free(data);}};
static HRESULT capture(HWND view,HANDLE stop,int source,int index,Notify notify,int limit){
    if(index<0||index>=modeCount||(source!=0&&source!=2))return E_INVALIDARG;
    Mode m=modes[index];
    Phone p;BYTE info[512]={};
    if(source==2&&!p.fetch(L"/status",info,511))return HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED);
    if(source==2&&strncmp((char*)info,"idle ",5))return HRESULT_FROM_WIN32(ERROR_BUSY);
    MediaCapture mf;Decode raw;raw.fmt=m;
    if(source==0){CHECKHR(mf.open(m));}
    else{
        p.profile=L"trace";
        if(!calibrate(p))return E_FAIL;
    }
    Block image;image.data=(BYTE*)malloc(m.size());
    if(!image.data)return E_OUTOFMEMORY;
    Renderer g;
    Timing timing;
    Report r={};int before=0,version=statsVersion;
    bool started=false;LONGLONG start=0;
    DWORD last=0;int total=0;
    while(WaitForSingleObject(stop,0)==WAIT_TIMEOUT){
        HRESULT hr=source==0?mf.read(image.data,m):
            p.read(m,image.data,stop)?S_OK:E_FAIL;
        if(hr==S_FALSE)continue;
        CHECKHR(hr);
        // MF timestamps are 100 ns system ticks. timebase instead maps the
        // phone's microseconds to our QPC clock relative to renderer startup.
        const auto now=us();
        const auto arrival=source==2?now-(MFGetSystemTime()-p.received)/10:now;
        if(version!=statsVersion){
            r={};before=0;start=now;version=statsVersion;timing.busyCount=0;
        }
        Decode* dec=source==2?p.decode:&raw;
        if(!started){
            CHECKHR(g.init(view,dec,false));started=true;start=now;
        }
        if(source!=2){
            DWORD hash=0; bool signal=false;
            for(int i=0;i<m.w*m.h;i+=251){hash=hash*31+image.data[i];signal|=image.data[i]!=16;}
            r.live=signal?1:0;
            if(total&&hash!=last)r.changes++;
            last=hash;
        }
        timing.poll(g);
        hr=g.draw(dec,image.data,false);CHECKHR(hr);
        LONGLONG origin=source==2?p.decode->outputPts/10+timebase:now;
        if(hr==S_FALSE)timing.busyCount++;
        else timing.add(g,origin,arrival,now,total<8);
        r.frames++;total++;
        r.skipped=timing.busyCount;
        if(source==2){
            r.live=1;
            r.decoded=p.decode->hwOutput?1:2;
            r.encode=(int)((p.encoded-p.inputPts)/10000);
            r.transport=(int)((arrival-(p.sent/10+timebase))/1000);
            r.decode=(int)((now-arrival)/1000);
        }
        r.draw=(int)((g.submitted-now)/1000);
        if(now-start>=1000000||total==limit){
            r.fps10=(int)((r.frames-before-(before?0:1))*10000000LL/(now-start+1));
            before=r.frames;start=now;
            timing.summarize();r.count=n10;r.p50=median10;r.p95=p9510;r.delay=measured?latency:-1;
            notify(&r);
        }
        if(limit&&total>=limit){
            Phone check;BYTE status[512]={};if(!check.fetch(L"/status",status,511))return E_ACCESSDENIED;
            char expect[80];snprintf(expect,sizeof(expect),"%d × %d  /  %d ",m.w,m.h,m.fps);
            r.live=r.live&&!strncmp((char*)status,expect,strlen(expect))&&strstr((char*)status,"sent=")&&!strstr((char*)status,"sent=0 ");
            notify(&r);return r.live?S_OK:MF_E_INVALIDMEDIATYPE;
        }
    }
    return S_OK;
}
EXPORT HRESULT RunPreview(HWND view,HANDLE stop,int source,int index,Notify notify,int limit){
    Runtime rt;
    measured=latency=n10=median10=p9510=0;resetStats();
    errorLine=0;
    return capture(view,stop,source,index,notify,limit);
}


EXPORT int ErrorStage(){return errorLine;}
