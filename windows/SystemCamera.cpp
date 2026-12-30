#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <stdio.h>
const GUID sourceId={0xbbacc781,0x9f24,0x4b2d,{0x85,0xe7,0x46,0x57,0x23,0xd7,0x72,0x64}};
const wchar_t name[]=L"AirLens";
const wchar_t id[]=L"{BBACC781-9F24-4B2D-85E7-465723D77264}";
#define M HRESULT STDMETHODCALLTYPE
struct VirtualCamera:IMFAttributes {
    virtual M AddDeviceSourceInfo(LPCWSTR)=0;
    virtual M AddProperty(void*,DWORD,const BYTE*,ULONG)=0;
    virtual M AddRegistryEntry(LPCWSTR,LPCWSTR,DWORD,const BYTE*,ULONG)=0;
    virtual M Start(IMFAsyncCallback*)=0;
    virtual M Stop()=0;
    virtual M Remove()=0;
};
#define CHECK(call) do{HRESULT h=(call);if(FAILED(h)){printf("Error %08lx: %s\n",(long)h,#call);return 1;}}while(0)
#include "Phone.h"
void operator delete(void* p) noexcept {if(p)HeapFree(GetProcessHeap(),0,p);}
int check(int index){
    if(index<0||index>=modeCount)return 2;
    Mode mode=modes[index];
    HMODULE dll=LoadLibraryW(L"AirLensMF.dll");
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
    for(int i=0;i<12;i++){
        CHECK(stream->RequestSample(nullptr));CHECK(stream->GetEvent(0,&ev));CHECK(ev->GetValue(&pv));ev->Release();
        if(pv.vt!=VT_UNKNOWN)return 4;
        IMFSample* sample;CHECK(pv.punkVal->QueryInterface(IID_PPV_ARGS(&sample)));PropVariantClear(&pv);
        IMFMediaBuffer* buf;CHECK(sample->GetBufferByIndex(0,&buf));BYTE* data;DWORD len;
        CHECK(buf->Lock(&data,nullptr,&len));if(len!=mode.size())return 5;
        long sum=0;for(int j=0;j<mode.w*mode.h;j++)sum+=data[j];
        if(sum>16*mode.w*mode.h)received++;
        printf("NV12 bytes=%lu mean=%ld\n",len,sum/(mode.w*mode.h));
        buf->Unlock();buf->Release();sample->Release();
    }
    stream->Release();CHECK(src->Stop());CHECK(src->Shutdown());src->Release();a->ShutdownObject();a->Release();
    return received?0:6;
}
bool listed(bool show=false){
    Ptr<IMFAttributes> a;
    if(FAILED(MFCreateAttributes(a.out(),1)))return false;
    a->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
    IMFActivate** list=nullptr;UINT32 count=0;
    if(FAILED(MFEnumDeviceSources(a,&list,&count)))return false;
    bool ok=false;
    for(UINT32 i=0;i<count;i++){
        WCHAR* label=nullptr;UINT32 n=0;
        if(SUCCEEDED(list[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME,&label,&n))){
            if(!wcsncmp(label,L"AirLens (",9)||!wcscmp(label,L"AirLens"))ok=true;
            if(show&&!wcsncmp(label,L"AirLens",7)){
                char utf[512]={};WideCharToMultiByte(CP_UTF8,0,label,-1,utf,sizeof(utf),nullptr,nullptr);puts(utf);
            }
            CoTaskMemFree(label);
        }
        list[i]->Release();
    }
    CoTaskMemFree(list);return ok;
}
int main(int argc,char**argv){
    CHECK(CoInitializeEx(nullptr,COINIT_MULTITHREADED));CHECK(MFStartup(MF_VERSION));
    if(argc==2&&!strcmp(argv[1],"provision")){
        air::Identity machine;
        return machine.open(true)?0:12;
    }
    if(argc==2&&!strcmp(argv[1],"devices")){listed(true);return 0;}
    if((argc==2||argc==3)&&!strcmp(argv[1],"forget")){
        Phone p;if(!p.endpoint.ready)return 0;
        if(argc==3&&strcmp(p.endpoint.id,argv[2]))return 2;
        BYTE answer[8]={};bool remote=p.fetch(L"/forget",answer,7)==2;
        if(!p.endpoint.release())return 5;
        return remote?0:13;
    }
    if(argc==3&&!strcmp(argv[1],"api")){
        Phone p;BYTE answer[2048]={};wchar_t path[256];
        if(!MultiByteToWideChar(CP_UTF8,0,argv[2],-1,path,256)||!p.fetch(path,answer,2047))return 11;
        puts((char*)answer);return 0;
    }
    if((argc==2||argc==3)&&!strcmp(argv[1],"resolve")){
        Phone p;
        p.enroll=true;p.pin[0]=0;
        if(argc==3){
            p.endpoint.id[0]=0;
            if(!strcmp(argv[2],"auto"))p.endpoint.ip[0]=0;
            else if(!MultiByteToWideChar(CP_UTF8,0,argv[2],-1,p.endpoint.ip,32))return 2;
        }
        if(!p.connect())return 1;
        BYTE id[38]={};if(p.fetch(L"/identity",id,37)!=36||!air::Endpoint::valid((char*)id))id[0]=0;
        printf("%ls %s\n",p.endpoint.ip,id);return 0;
    }
    if(argc==3&&!strcmp(argv[1],"check"))return check(atoi(argv[2]));
    if(argc==2&&!strcmp(argv[1],"listed"))return listed()?0:1;
    if(argc!=2||(strcmp(argv[1],"start")&&strcmp(argv[1],"remove")))return 2;
    HMODULE lib=LoadLibraryExW(L"mfsensorgroup.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    using Create=HRESULT(WINAPI*)(int,int,int,LPCWSTR,LPCWSTR,const GUID*,ULONG,VirtualCamera**);
    auto create=lib?(Create)GetProcAddress(lib,"MFCreateVirtualCamera"):nullptr;
    if(!create){printf("Requires Windows 11\n");return 1;}
    VirtualCamera* cam=nullptr;
    CHECK(create(0,1,0,name,id,nullptr,0,&cam));
    if(!strcmp(argv[1],"remove")){CHECK(cam->Remove());printf("Removed\n");}
    else{
        HRESULT result=cam->Start(nullptr);
        if(FAILED(result)){
            printf("Start returned %08lx, verifying registration\n",(long)result);
            Sleep(900);
            if(!listed()){cam->Release();return 1;}
        }
        printf("AirLens registered\n");
    }
    cam->Release();MFShutdown();CoUninitialize();
    return 0;
}
