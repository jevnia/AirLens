#pragma once
#include "Parameters.h"
#include <mfreadwrite.h>
#include <ks.h>
#include <ksmedia.h>

static LONG errorLine;
#define CHECKHR(x) do{HRESULT rc=(x);if(FAILED(rc)){if(!errorLine)errorLine=__LINE__;return rc;}}while(0)
const GUID mfClass={0xbbacc781,0x9f24,0x4b2d,{0x85,0xe7,0x46,0x57,0x23,0xd7,0x72,0x64}};
const GUID ksControl={0x28f54685,0x06fd,0x11d2,{0xb2,0x7a,0x00,0xa0,0xc9,0x22,0x31,0x96}};
struct CameraKS:IUnknown{
    virtual HRESULT STDMETHODCALLTYPE KsProperty(KSPROPERTY*,ULONG,void*,ULONG,ULONG*)=0;
};

struct WinControls {
    Ptr<IMFActivate> activate;
    Ptr<IMFMediaSource> source;
    Ptr<CameraKS> ks;
    ~WinControls(){if(source.p)source->Shutdown();if(activate.p)activate->ShutdownObject();}
    HRESULT open(){
        CHECKHR(CoCreateInstance(mfClass,nullptr,CLSCTX_INPROC_SERVER,IID_IMFActivate,(void**)activate.out()));
        CHECKHR(activate->ActivateObject(IID_IMFMediaSource,(void**)source.out()));
        return source->QueryInterface(ksControl,(void**)ks.out());
    }
    HRESULT call(long prop,long value,long flags,Parameter* out){
        KSPROPERTY_CAMERACONTROL_S p={};ULONG bytes=0;
        p.Property.Set=PROPSETID_VIDCAP_CAMERACONTROL;p.Property.Id=prop;
        if(flags){
            p.Property.Flags=KSPROPERTY_TYPE_SET;p.Flags=flags;p.Value=value;
            CHECKHR(ks->KsProperty(&p.Property,sizeof(p.Property),&p,sizeof(p),&bytes));
        }
        struct Range{KSPROPERTY_DESCRIPTION d;KSPROPERTY_MEMBERSHEADER h;KSPROPERTY_STEPPING_LONG range;} r={};
        p.Property.Flags=KSPROPERTY_TYPE_BASICSUPPORT;
        CHECKHR(ks->KsProperty(&p.Property,sizeof(p.Property),&r,sizeof(r),&bytes));
        if(bytes<sizeof(r))return E_FAIL;
        out->lo=r.range.Bounds.SignedMinimum;out->hi=r.range.Bounds.SignedMaximum;out->step=r.range.SteppingDelta;
        p.Property.Flags=KSPROPERTY_TYPE_GET;
        CHECKHR(ks->KsProperty(&p.Property,sizeof(p.Property),&p,sizeof(p),&bytes));
        out->caps=p.Capabilities;out->value=p.Value;out->flags=p.Flags;
        out->def=prop==2?0:prop==4?-7:out->lo;
        return S_OK;
    }
};

struct MediaCapture {
    Ptr<IMFMediaSource> source;
    Ptr<IMFSourceReader> reader;
    ~MediaCapture(){reader.clear();if(source.p)source->Shutdown();}
    HRESULT open(Mode m){
        Ptr<IMFAttributes> attrs;
        CHECKHR(MFCreateAttributes(attrs.out(),2));
        CHECKHR(attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID));
        IMFActivate** list=nullptr;UINT32 count=0;
        CHECKHR(MFEnumDeviceSources(attrs,&list,&count));
        HRESULT hr=MF_E_NOT_FOUND;
        for(UINT32 i=0;i<count;i++){
            WCHAR* label=nullptr;UINT32 n=0;
            if(!source.p&&SUCCEEDED(list[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME,&label,&n))&&
              (!wcsncmp(label,L"AirLens (",9)||!wcscmp(label,L"AirLens")))
                hr=list[i]->ActivateObject(IID_IMFMediaSource,(void**)source.out());
            CoTaskMemFree(label);list[i]->Release();
        }
        CoTaskMemFree(list);CHECKHR(hr);
        CHECKHR(MFCreateSourceReaderFromMediaSource(source,nullptr,reader.out()));
        for(int i=0;i<128;i++){
            Ptr<IMFMediaType> type;
            if(FAILED(reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,i,type.out())))break;
            GUID sub={};UINT32 w,h,n,d;
            if(FAILED(type->GetGUID(MF_MT_SUBTYPE,&sub))||sub!=MFVideoFormat_NV12||
               FAILED(MFGetAttributeSize(type,MF_MT_FRAME_SIZE,&w,&h))||w!=m.w||h!=m.h||
               FAILED(MFGetAttributeRatio(type,MF_MT_FRAME_RATE,&n,&d))||!d||n!=m.fps*d)continue;
            return reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,nullptr,type);
        }
        return MF_E_INVALIDMEDIATYPE;
    }
    HRESULT read(BYTE* dest,Mode m){
        Ptr<IMFSample> s;DWORD flags=0;LONGLONG stamp;
        CHECKHR(reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM,0,nullptr,&flags,&stamp,s.out()));
        if(flags&(MF_SOURCE_READERF_ERROR|MF_SOURCE_READERF_ENDOFSTREAM|MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED))return E_FAIL;
        if(!s.p)return S_FALSE;
        Ptr<IMFMediaBuffer> b;CHECKHR(s->ConvertToContiguousBuffer(b.out()));
        BYTE* data=nullptr;DWORD len=0;
        CHECKHR(b->Lock(&data,nullptr,&len));
        if(len==m.size())memcpy(dest,data,len);
        b->Unlock();return len==m.size()?S_OK:MF_E_INVALIDMEDIATYPE;
    }
};
