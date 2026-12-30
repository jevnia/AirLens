// Keep one system camera reader open while the test phone app is restarted.
// Never save images. Refuse to begin if a client is already streaming.
#define WIN32_LEAN_AND_MEAN
#define AIR_TEST
#include <windows.h>
#include <initguid.h>
#include "Phone.h"
void* operator new(size_t n){return HeapAlloc(GetProcessHeap(),HEAP_GENERATE_EXCEPTIONS,n);}
void operator delete(void* p) noexcept {if(p)HeapFree(GetProcessHeap(),0,p);}
#include "Capture.h"
static HRESULT test(){
    Phone phone;BYTE status[512]={};
    if(!phone.fetch(L"/status",status,511)||strncmp((const char*)status,"idle ",5))return E_ACCESSDENIED;
    MediaCapture camera;
    Mode m=modes[12];CHECKHR(camera.open(m));
    static BYTE pixels[1080*1440*3/2];
    DWORD last=0;int before=0,slate=0,after=0;
    auto start=GetTickCount64(),loss=start,recovered=start;
    while(GetTickCount64()-start<40000&&after<90){
        HRESULT hr=camera.read(pixels,m);
        if(hr==S_FALSE)continue;
        CHECKHR(hr);
        bool live=false;DWORD hash=0;
        for(int i=0;i<m.w*m.h;i+=251){hash=hash*31+pixels[i];live|=pixels[i]!=16;}
        if(live&&hash!=last){
            if(!slate){
                if(++before==90){puts("READY");fflush(stdout);}
            }else if(after++==0)recovered=GetTickCount64();
        }else if(!live&&before>=90&&slate++==0){
            loss=GetTickCount64();puts("LOST");fflush(stdout);
        }
        last=hash;
    }
    printf("one MF reader, changed before=%d disconnected=%d changed after=%d observed gap=%lldms\n",before,slate,after,(long long)(recovered-loss));
    return after==90?S_OK:E_FAIL;
}
int main(){
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);MFStartup(MF_VERSION);
    auto hr=test();MFShutdown();CoUninitialize();
    if(FAILED(hr))printf("hr=%08lx at %ld\n",hr,errorLine);
    return FAILED(hr);
}
