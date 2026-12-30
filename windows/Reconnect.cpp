#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <stdio.h>
const GUID sourceId={0xbbacc781,0x9f24,0x4b2d,{0x85,0xe7,0x46,0x57,0x23,0xd7,0x72,0x64}};
// Integration test for the installed MF component. Use only on an idle test device.
#define CHECK(call) do{HRESULT h=(call);if(FAILED(h)){printf("Error %08lx: %s\n",(long)h,#call);return 1;}}while(0)
#include "Phone.h"
void operator delete(void* p) noexcept {if(p)HeapFree(GetProcessHeap(),0,p);}
int check(int index){
    if(index<0||index>=modeCount)return 2;
    Mode mode=modes[index];
    wchar_t path[MAX_PATH];DWORD bytes=sizeof(path);
    if(RegGetValueW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\Classes\\CLSID\\{BBACC781-9F24-4B2D-85E7-465723D77264}\\InprocServer32",nullptr,RRF_RT_REG_SZ,nullptr,path,&bytes)!=ERROR_SUCCESS)return 19;
    if(_wcsicmp(path,L"C:\\Program Files\\AirLens\\AirLensMF-1.0.1.dll"))return 20;
    HMODULE dll=LoadLibraryW(path);
    if(!dll){printf("Cannot load camera module: %lu\n",GetLastError());return 1;}
    auto factory=(decltype(&DllGetClassObject))GetProcAddress(dll,"DllGetClassObject");
    if(!factory)return 2;
    IClassFactory* f;IMFActivate* a;IMFMediaSourceEx* src;IMFPresentationDescriptor* pd;
    CHECK(factory(sourceId,IID_PPV_ARGS(&f)));
    CHECK(f->CreateInstance(nullptr,IID_PPV_ARGS(&a)));f->Release();
    CHECK(a->ActivateObject(IID_PPV_ARGS(&src)));
    CHECK(src->CreatePresentationDescriptor(&pd));
    BOOL selected;IMFStreamDescriptor* sd;IMFMediaTypeHandler* handler;IMFMediaType* type;
    CHECK(pd->GetStreamDescriptorByIndex(0,&selected,&sd));CHECK(sd->GetMediaTypeHandler(&handler));
    CHECK(handler->GetMediaTypeByIndex(index,&type));CHECK(handler->SetCurrentMediaType(type));
    type->Release();handler->Release();sd->Release();
    PROPVARIANT pos={};CHECK(src->Start(pd,nullptr,&pos));pd->Release();
    IMFMediaEvent* ev;CHECK(src->GetEvent(0,&ev));PROPVARIANT pv={};
    CHECK(ev->GetValue(&pv));ev->Release();
    if(pv.vt!=VT_UNKNOWN)return 3;
    IMFMediaStream* stream;CHECK(pv.punkVal->QueryInterface(IID_PPV_ARGS(&stream)));
    PropVariantClear(&pv);
    CHECK(stream->GetEvent(0,&ev));ev->Release();
    int received=0;
    for(int i=0;i<60;i++){
        CHECK(stream->RequestSample(nullptr));CHECK(stream->GetEvent(0,&ev));
        CHECK(ev->GetValue(&pv));ev->Release();if(pv.vt!=VT_UNKNOWN)return 4;
        IMFSample* sample;CHECK(pv.punkVal->QueryInterface(IID_PPV_ARGS(&sample)));PropVariantClear(&pv);
        UINT32 slate=0;sample->GetUINT32(MFSampleExtension_Discontinuity,&slate);
        if(!slate)received++;sample->Release();
    }
    // A second client must not take over the existing session.
    Phone other;HINTERNET second=other.request(L"/live/1280/720/30");
    if(second){WinHttpCloseHandle(second);return 12;}
    stream->Release();CHECK(src->Stop());CHECK(src->Shutdown());src->Release();a->ShutdownObject();a->Release();
    printf("MF received=%d second connection rejected\n",received);
    return received>=50?0:6;
}

int main(){
    CHECK(CoInitializeEx(nullptr,COINIT_MULTITHREADED));CHECK(MFStartup(MF_VERSION));
    Phone phone;BYTE status[256]={};
    if(!phone.fetch(L"/status",status,255)||strncmp((char*)status,"idle back",9))return 21;
    for(int i=0;i<2;i++){
        int rc=check(0);if(rc)return rc;Sleep(1300);
        if(!phone.fetch(L"/status",status,255)||strncmp((char*)status,"idle back",9))return 22;
    }
    return 0;
}
