// Standalone MF source test. No registration, machine key, or real binding writes.
#define AIR_PAIR_TEST
#include "Native.cpp"
namespace air { NCRYPT_KEY_HANDLE ephemeral=0; }
#define CHECK(call) do{HRESULT h=(call);if(FAILED(h)){printf("Error %08lx: %s\n",(long)h,#call);return 1;}}while(0)
int check(int index){
    if(index<0||index>=modeCount)return 2;
    Mode mode=modes[index];
    auto factory=DllGetClassObject;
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
    bool first=!air::Endpoint().ready;
    if(first){
        Sleep(1500);
        if(!air::Endpoint().empty)return 7;
        puts("Source activated without sample or enrollment. Requesting first sample now.");fflush(stdout);
    }
    int received=0,changes=0;DWORD previous=0;
    auto end=GetTickCount64()+(first?60000:10000);
    while(GetTickCount64()<end&&received<90){
        CHECK(stream->RequestSample(nullptr));CHECK(stream->GetEvent(0,&ev));
        CHECK(ev->GetValue(&pv));ev->Release();if(pv.vt!=VT_UNKNOWN)return 4;
        IMFSample* sample;CHECK(pv.punkVal->QueryInterface(IID_PPV_ARGS(&sample)));PropVariantClear(&pv);
        UINT32 slate=0;sample->GetUINT32(MFSampleExtension_Discontinuity,&slate);
        if(!slate){
            IMFMediaBuffer* b;CHECK(sample->GetBufferByIndex(0,&b));BYTE* pixels;DWORD len;
            CHECK(b->Lock(&pixels,nullptr,&len));if(len!=mode.size())return 5;
            DWORD hash=0;for(int j=0;j<mode.w*mode.h;j+=251)hash=hash*31+pixels[j];
            if(received&&hash!=previous)changes++;
            previous=hash;received++;b->Unlock();b->Release();
        }
        sample->Release();
    }
    stream->Release();CHECK(src->Stop());CHECK(src->Shutdown());src->Release();a->ShutdownObject();a->Release();
    printf("first=%d frames=%d changes=%d bound=%d\n",first,received,changes,air::Endpoint().ready);
    return received==90&&changes>=80&&air::Endpoint().ready?0:6;
}
int main(){
    CHECK(CoInitializeEx(nullptr,COINIT_MULTITHREADED));CHECK(MFStartup(MF_VERSION));
    NCRYPT_PROV_HANDLE provider=0;
    if(NCryptOpenStorageProvider(&provider,MS_KEY_STORAGE_PROVIDER,0)||
       NCryptCreatePersistedKey(provider,&air::ephemeral,NCRYPT_ECDSA_P256_ALGORITHM,nullptr,0,0)||
       NCryptFinalizeKey(air::ephemeral,0))return 22;
    int rc=check(12);
    if(!rc){Sleep(1200);rc=check(12);}
    if(air::Endpoint().ready){
        Sleep(1000);
        Phone test;BYTE reply[4]={};
        if(test.fetch(L"/forget",reply,3)!=2||strcmp((char*)reply,"ok")||!test.endpoint.release())return 23;
        puts("Test authorization removed");
    }
    NCryptFreeObject(air::ephemeral);NCryptFreeObject(provider);MFShutdown();CoUninitialize();
    return rc;
}
