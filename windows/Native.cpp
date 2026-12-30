#define WIN32_LEAN_AND_MEAN
#define AIRLENS_MF
#include <windows.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <ks.h>
#include <ksmedia.h>
#include "Phone.h"
#include "Parameters.h"
extern "C" void __cxa_pure_virtual(){RaiseFailFastException(nullptr,nullptr,0);}

// Small ABI extensions absent from the MinGW headers. See the Windows 11 SDK.
const GUID stream2={0xc5bc37d6,0x75c7,0x46a1,{0xa1,0x32,0x81,0xb5,0xf7,0x23,0xc2,0x0f}};
const GUID allocatorCtl={0xda62b958,0x3a38,0x4a97,{0xbd,0x27,0x14,0x9c,0x64,0x0c,0x07,0x71}};
const GUID ksCtl={0x28f54685,0x06fd,0x11d2,{0xb2,0x7a,0x00,0xa0,0xc9,0x22,0x31,0x96}};
const GUID streamId={0x11bd5120,0xd124,0x446b,{0x88,0xe6,0x17,6,2,0x57,0xff,0xf9}};
const GUID category={0x2939e7b8,0xa62e,0x4579,{0xb6,0x74,0xd4,7,0x3d,0xfa,0xbb,0xba}};
const GUID capture={0xfb6c4281,0x0353,0x11d1,{0x90,0x5f,0x00,0x00,0xc0,0xcc,0x16,0xba}};
const GUID shared={0x1CB378E9,0xB279,0x41D4,{0xAF,0x97,0x34,0xA2,0x43,0xE6,0x83,0x20}};
const GUID frameType={0x17145fd1,0x1b2b,0x423c,{0x80,1,0x2b,0x68,0x33,0xed,0x35,0x88}};
const GUID sourceId={0xbbacc781,0x9f24,0x4b2d,{0x85,0xe7,0x46,0x57,0x23,0xd7,0x72,0x64}};
void* operator new(size_t n){return HeapAlloc(GetProcessHeap(),HEAP_GENERATE_EXCEPTIONS,n);}
void operator delete(void *p) noexcept {if(p)HeapFree(GetProcessHeap(),0,p);}
#define M HRESULT STDMETHODCALLTYPE
#define TRY(x) do{HRESULT result=(x);if(FAILED(result))return result;}while(0)
#define REFS(T) LONG refs=1; ULONG STDMETHODCALLTYPE AddRef(){return InterlockedIncrement(&refs);} ULONG STDMETHODCALLTYPE Release(){LONG k=InterlockedDecrement(&refs);if(!k)delete static_cast<T*>(this);return k;}
#define GIVE(I) {*out=static_cast<I*>(this);AddRef();return S_OK;}
#define QI(I) if(iid==__uuidof(I))GIVE(I)
#define EVENT_API \
 M GetEvent(DWORD flags,IMFMediaEvent** ev){return q->GetEvent(flags,ev);} \
 M BeginGetEvent(IMFAsyncCallback* cb,IUnknown* s){return q->BeginGetEvent(cb,s);} \
 M EndGetEvent(IMFAsyncResult* r,IMFMediaEvent** ev){return q->EndGetEvent(r,ev);} \
 M QueueEvent(MediaEventType t,REFGUID id,HRESULT hr,const PROPVARIANT* v){return q->QueueEventParamVar(t,id,hr,v);}
static LONG objects=0;
struct Lifetime { Lifetime(){InterlockedIncrement(&objects);} ~Lifetime(){InterlockedDecrement(&objects);} };
template<class T> struct Ref {
    T* p=nullptr;
    ~Ref(){if(p)p->Release();}
    T* operator->() const{return p;}
    operator T*() const{return p;}
    T** addr(){return &p;}
    HRESULT copy(T** out){if(!out)return E_POINTER;*out=p;if(!p)return MF_E_SHUTDOWN;p->AddRef();return S_OK;}
};
struct Stream2: IMFMediaStream {virtual M SetStreamState(int)=0;virtual M GetStreamState(int*)=0;};
struct Allocator: IUnknown {virtual M SetDefaultAllocator(DWORD,IUnknown*)=0;virtual M GetAllocatorUsage(DWORD,DWORD*,int*)=0;};
struct Controls: IUnknown {
    virtual M KsProperty(KSPROPERTY*,ULONG,void*,ULONG,ULONG*)=0;
    virtual M KsMethod(KSMETHOD*,ULONG,void*,ULONG,ULONG*)=0;
    virtual M KsEvent(KSEVENT*,ULONG,void*,ULONG,ULONG*)=0;
};
struct Guard{
    SRWLOCK* l;
    Guard(SRWLOCK& lock):l(&lock){AcquireSRWLockExclusive(l);}
    ~Guard(){ReleaseSRWLockExclusive(l);}
};

struct Stream:Stream2,Lifetime {
    REFS(Stream)
    EVENT_API
    Ref<IMFMediaEventQueue> q;
    Ref<IMFStreamDescriptor> desc;
    Ref<IMFAttributes> attrs;
    IMFMediaSource* source=nullptr;
    SRWLOCK lock=SRWLOCK_INIT;
    HANDLE quit=CreateEventW(nullptr,TRUE,FALSE,nullptr),pending=CreateSemaphoreW(nullptr,0,64,nullptr),thread=nullptr;
    int state=0;
    IUnknown* requests[64]={};
    unsigned head=0,tail=0;
    Mode mode=modes[defaultMode];
    ~Stream(){stop();CloseHandle(quit);CloseHandle(pending);}
    M QueryInterface(REFIID iid,void**out){
        if(!out)return E_POINTER;*out=nullptr;
        if(iid==IID_IUnknown||iid==stream2)GIVE(Stream2)
        QI(IMFMediaStream) QI(IMFMediaEventGenerator)
        return E_NOINTERFACE;
    }
    HRESULT init(IMFMediaSource *s){
        TRY(MFCreateEventQueue(q.addr()));
        TRY(MFCreateAttributes(attrs.addr(),6));
        TRY(attrs->SetGUID(category,capture));TRY(attrs->SetUINT32(streamId,0));
        TRY(attrs->SetUINT32(shared,TRUE));TRY(attrs->SetUINT32(frameType,1));
        Ref<IMFMediaType> types[modeCount];
        IMFMediaType* formats[modeCount];
        for(int i=0;i<modeCount;i++){
        auto& type=types[i];
        auto m=modes[i];
        int W=m.w,H=m.h,size=m.size();
        TRY(MFCreateMediaType(type.addr()));
        TRY(type->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video));
        TRY(type->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_NV12));
        TRY(MFSetAttributeSize(type,MF_MT_FRAME_SIZE,W,H));
        TRY(MFSetAttributeRatio(type,MF_MT_FRAME_RATE,m.fps,1));
        TRY(MFSetAttributeRatio(type,MF_MT_FRAME_RATE_RANGE_MIN,m.fps,1));
        TRY(MFSetAttributeRatio(type,MF_MT_FRAME_RATE_RANGE_MAX,m.fps,1));
        TRY(MFSetAttributeRatio(type,MF_MT_PIXEL_ASPECT_RATIO,1,1));
        TRY(type->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive));
        TRY(type->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT,TRUE));
        TRY(type->SetUINT32(MF_MT_FIXED_SIZE_SAMPLES,TRUE));
        TRY(type->SetUINT32(MF_MT_SAMPLE_SIZE,size));
        TRY(type->SetUINT32(MF_MT_DEFAULT_STRIDE,W));
        TRY(type->SetUINT32(MF_MT_AVG_BITRATE,(UINT32)((LONGLONG)m.fps*size*8)));
        formats[i]=type.p;
        }
        TRY(MFCreateStreamDescriptor(0,modeCount,formats,desc.addr()));
        TRY(attrs->CopyAllItems(desc));
        Ref<IMFMediaTypeHandler> handler;
        TRY(desc->GetMediaTypeHandler(handler.addr()));TRY(handler->SetCurrentMediaType(formats[defaultMode]));
        source=s;return S_OK;
    }
    M GetMediaSource(IMFMediaSource** out){
        Guard g(lock);if(!out)return E_POINTER;*out=source;
        if(!source)return MF_E_SHUTDOWN;source->AddRef();return S_OK;
    }
    M GetStreamDescriptor(IMFStreamDescriptor** out){return desc.copy(out);}
    M GetStreamState(int* s){if(!s)return E_POINTER;Guard g(lock);*s=state;return S_OK;}
    M SetStreamState(int s){Guard g(lock);if(s<0||s>2)return E_INVALIDARG;state=s;return S_OK;}
    M RequestSample(IUnknown* token){
        Guard g(lock);if(!source)return MF_E_SHUTDOWN;if(!state)return MF_E_INVALIDREQUEST;
        if(tail-head>=64)return MF_E_NOTACCEPTING;
        if(token)token->AddRef();requests[tail++%64]=token;
        ReleaseSemaphore(pending,1,nullptr);return S_OK;
    }
    static DWORD WINAPI pump(void* param){
        CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        ((Stream*)param)->work();CoUninitialize();return 0;
    }
    void work(){
        HANDLE waits[]={quit,pending};
        Phone phone;phone.automatic=true; // Only an actual sample request can enroll.
        LONGLONG last=0;
        while(WaitForMultipleObjects(2,waits,FALSE,INFINITE)==WAIT_OBJECT_0+1){
            Ref<IUnknown> token;
            {Guard g(lock);if(tail==head)continue;token.p=requests[head++%64];}
            HRESULT hr=sample(token,phone,last);
            if(FAILED(hr)){q->QueueEventParamVar(MEError,GUID{},hr,nullptr);break;}
        }
    }
    HRESULT sample(IUnknown* token,Phone& phone,LONGLONG& last){
        Ref<IMFSample> f;Ref<IMFMediaBuffer> b;
        DWORD size=mode.size();
        TRY(MFCreateSample(f.addr()));TRY(MFCreateMemoryBuffer(size,b.addr()));
        BYTE* pixels=nullptr;TRY(b->Lock(&pixels,nullptr,nullptr));
        bool live=phone.read(mode,pixels,quit);
        if(!live){memset(pixels,16,mode.w*mode.h);memset(pixels+mode.w*mode.h,128,size/3);}
        TRY(b->Unlock());TRY(b->SetCurrentLength(size));TRY(f->AddBuffer(b));
        // Live frames are already clocked by the sensor. A second timer accumulates
        // network jitter into a growing queue. Only pace the disconnected slate.
        auto delay=(last+mode.ticks()-MFGetSystemTime())/10000;
        if(!live&&delay>0&&delay<500)WaitForSingleObject(quit,(DWORD)delay);
        if(WaitForSingleObject(quit,0)==WAIT_OBJECT_0)return S_OK;
        last=MFGetSystemTime();
        TRY(f->SetSampleTime(last));TRY(f->SetSampleDuration(mode.ticks()));
        if(!live)f->SetUINT32(MFSampleExtension_Discontinuity,TRUE);
        if(token)TRY(f->SetUnknown(MFSampleExtension_Token,token));
        return q->QueueEventParamUnk(MEMediaSample,GUID{},S_OK,f);
    }
    HRESULT choose(IMFPresentationDescriptor* pd){
        BOOL selected=FALSE;
        Ref<IMFStreamDescriptor> descriptor;
        TRY(pd->GetStreamDescriptorByIndex(0,&selected,descriptor.addr()));
        if(!selected)return MF_E_INVALIDREQUEST;
        Ref<IMFMediaTypeHandler> handler;Ref<IMFMediaType> type;
        TRY(descriptor->GetMediaTypeHandler(handler.addr()));
        TRY(handler->GetCurrentMediaType(type.addr()));
        UINT32 w,h,fps,den;GUID subtype;
        TRY(type->GetGUID(MF_MT_SUBTYPE,&subtype));
        TRY(MFGetAttributeSize(type,MF_MT_FRAME_SIZE,&w,&h));
        TRY(MFGetAttributeRatio(type,MF_MT_FRAME_RATE,&fps,&den));
        int i=den?findMode(w,h,fps/den):-1;
        if(i<0||subtype!=MFVideoFormat_NV12)return MF_E_INVALIDMEDIATYPE;
        if(thread)stop();
        mode=modes[i];
        Ref<IMFMediaTypeHandler> own;
        TRY(desc->GetMediaTypeHandler(own.addr()));
        return own->SetCurrentMediaType(type);
    }
    HRESULT start(){
        if(!thread){
            ResetEvent(quit);thread=CreateThread(nullptr,0,pump,this,0,nullptr);
            if(!thread)return E_FAIL;
        }
        SetStreamState(2);return q->QueueEventParamVar(MEStreamStarted,GUID{},S_OK,nullptr);
    }
    void stop(){
        SetStreamState(0);SetEvent(quit);
        if(thread){WaitForSingleObject(thread,INFINITE);CloseHandle(thread);thread=nullptr;}
        while(head!=tail){auto* t=requests[head++%64];if(t)t->Release();}
        while(WaitForSingleObject(pending,0)==WAIT_OBJECT_0){}
    }
    void shutdown(){
        {Guard g(lock);source=nullptr;}
        stop();if(q.p)q->Shutdown();
    }
};

struct Source:IMFMediaSourceEx,IMFGetService,Allocator,Controls,Lifetime {
    REFS(Source)
    EVENT_API
    Ref<IMFMediaEventQueue> q;
    Ref<IMFAttributes> attrs;
    Ref<IMFPresentationDescriptor> presentation;
    Ref<Stream> stream;
    bool started=false,closed=false;
    SRWLOCK guard=SRWLOCK_INIT;
    ~Source(){Shutdown();}
    M QueryInterface(REFIID iid,void**out){
        if(!out)return E_POINTER;*out=nullptr;
        if(iid==IID_IUnknown)GIVE(IMFMediaSourceEx)
        if(iid==allocatorCtl)GIVE(Allocator)
        if(iid==ksCtl)GIVE(Controls)
        QI(IMFMediaSourceEx) QI(IMFMediaSource) QI(IMFMediaEventGenerator) QI(IMFGetService)
        return E_NOINTERFACE;
    }
    HRESULT init(IMFAttributes* cfg){
        TRY(MFCreateEventQueue(q.addr()));TRY(MFCreateAttributes(attrs.addr(),8));
        if(cfg)TRY(cfg->CopyAllItems(attrs));
        stream.p=new Stream;TRY(stream->init(this));
        IMFStreamDescriptor* descriptors[]={stream->desc.p};
        TRY(MFCreatePresentationDescriptor(1,descriptors,presentation.addr()));
        return presentation->SelectStream(0);
    }
    M GetCharacteristics(DWORD* flags){if(!flags)return E_POINTER;*flags=MFMEDIASOURCE_IS_LIVE;return S_OK;}
    M CreatePresentationDescriptor(IMFPresentationDescriptor** out){return presentation->Clone(out);}
    M Start(IMFPresentationDescriptor* pd,const GUID* format,const PROPVARIANT* pos){
        Guard g(guard);if(closed)return MF_E_SHUTDOWN;
        if(!pd||!pos)return E_INVALIDARG;if(format&&*format!=GUID{})return MF_E_UNSUPPORTED_TIME_FORMAT;
        TRY(stream->choose(pd));
        TRY(q->QueueEventParamUnk(started?MEUpdatedStream:MENewStream,GUID{},S_OK,static_cast<IMFMediaStream*>(stream.p)));
        started=true;TRY(stream->start());
        PROPVARIANT start={};start.vt=VT_I8;start.hVal.QuadPart=MFGetSystemTime();
        return q->QueueEventParamVar(MESourceStarted,GUID{},S_OK,&start);
    }
    M Stop(){
        Guard g(guard);if(closed)return MF_E_SHUTDOWN;
        stream->stop();stream->q->QueueEventParamVar(MEStreamStopped,GUID{},S_OK,nullptr);
        return q->QueueEventParamVar(MESourceStopped,GUID{},S_OK,nullptr);
    }
    M Pause(){return MF_E_INVALID_STATE_TRANSITION;}
    M Shutdown(){
        Guard g(guard);if(closed)return S_OK;closed=true;
        if(stream.p)stream->shutdown();if(q.p)q->Shutdown();return S_OK;
    }
    M GetSourceAttributes(IMFAttributes** a){return attrs.copy(a);}
    M GetStreamAttributes(DWORD id,IMFAttributes** a){return id?MF_E_INVALIDSTREAMNUMBER:stream->attrs.copy(a);}
    M SetD3DManager(IUnknown*){return E_NOTIMPL;}
    M SetDefaultAllocator(DWORD,IUnknown*){return E_NOTIMPL;}
    M GetAllocatorUsage(DWORD id,DWORD* input,int* mode){
        if(!input||!mode)return E_POINTER;*input=id;*mode=1;return S_OK;
    }
    M GetService(REFGUID,REFIID,LPVOID* o){if(o)*o=nullptr;return MF_E_UNSUPPORTED_SERVICE;}
    M KsMethod(KSMETHOD*,ULONG,void*,ULONG,ULONG*){return E_NOTIMPL;}
    M KsEvent(KSEVENT*,ULONG,void*,ULONG,ULONG*){return E_NOTIMPL;}
    M KsProperty(KSPROPERTY* p,ULONG n,void* data,ULONG len,ULONG* written){
        if(!p||n<sizeof(KSPROPERTY)||!written)return E_INVALIDARG;
        *written=0;
        if(p->Set!=PROPSETID_VIDCAP_CAMERACONTROL)return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND);
        if(!Parameter::name(p->Id))return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND);
        Parameter param;
        if(p->Flags&KSPROPERTY_TYPE_BASICSUPPORT){
            TRY(param.query(p->Id));
            ULONG need=sizeof(KSPROPERTY_DESCRIPTION)+sizeof(KSPROPERTY_MEMBERSHEADER)+sizeof(KSPROPERTY_STEPPING_LONG);
            if(!data||len<sizeof(ULONG)){*written=need;return HRESULT_FROM_WIN32(ERROR_MORE_DATA);}
            *(ULONG*)data=KSPROPERTY_TYPE_GET|KSPROPERTY_TYPE_SET;*written=sizeof(ULONG);
            if(len>=sizeof(KSPROPERTY_DESCRIPTION)){
                auto d=(KSPROPERTY_DESCRIPTION*)data;
                d->DescriptionSize=need;d->PropTypeSet.Set=KSPROPTYPESETID_General;d->PropTypeSet.Id=VT_I4;
                d->PropTypeSet.Flags=0;d->MembersListCount=1;d->Reserved=0;*written=sizeof(*d);
                if(len>=need){
                    auto m=(KSPROPERTY_MEMBERSHEADER*)(d+1);
                    m->MembersFlags=KSPROPERTY_MEMBER_STEPPEDRANGES;m->MembersSize=sizeof(KSPROPERTY_STEPPING_LONG);m->MembersCount=1;m->Flags=0;
                    auto r=(KSPROPERTY_STEPPING_LONG*)(m+1);
                    r->SteppingDelta=param.step;r->Reserved=0;r->Bounds.SignedMinimum=param.lo;
                    r->Bounds.SignedMaximum=param.hi;*written=need;
                }
            }
            return S_OK;
        }
        using Control=KSPROPERTY_CAMERACONTROL_S;
        if(!data||len<sizeof(Control)){*written=sizeof(Control);return HRESULT_FROM_WIN32(ERROR_MORE_DATA);}
        auto c=(Control*)data;
        if(p->Flags&KSPROPERTY_TYPE_SET){
            TRY(param.query(p->Id,c->Value,c->Flags,true));
        }else if(p->Flags&KSPROPERTY_TYPE_GET){
            TRY(param.query(p->Id));
        }else return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND);
        c->Value=param.value;c->Flags=param.flags;c->Capabilities=param.caps;
        *written=sizeof(Control);return S_OK;
    }
};

struct Activate:IMFActivate,Lifetime {
    REFS(Activate)
    Ref<IMFAttributes> attrs;
    Source* source=nullptr;
    ~Activate(){DetachObject();}
    M QueryInterface(REFIID iid,void**out){
        if(!out)return E_POINTER;*out=nullptr;
        if(iid==IID_IUnknown)GIVE(IMFActivate)
        QI(IMFActivate) QI(IMFAttributes)
        return E_NOINTERFACE;
    }
    M ActivateObject(REFIID iid,void**out){
        if(!source){
            auto s=new Source;
            HRESULT hr=s->init(attrs);
            if(FAILED(hr)){s->Release();return hr;}
            source=s;
        }
        return source->QueryInterface(iid,out);
    }
    M ShutdownObject(){if(source)source->Shutdown();return DetachObject();}
    M DetachObject(){if(source){source->Release();source=nullptr;}return S_OK;}
#define F(name,args,pass) M name args {return attrs->name pass;}
    F(GetItem,(REFGUID a,PROPVARIANT*b),(a,b))
    F(GetItemType,(REFGUID a,MF_ATTRIBUTE_TYPE*b),(a,b))
    F(CompareItem,(REFGUID a,REFPROPVARIANT b,BOOL*c),(a,b,c))
    F(Compare,(IMFAttributes*a,MF_ATTRIBUTES_MATCH_TYPE b,BOOL*c),(a,b,c))
    F(GetUINT32,(REFGUID a,UINT32*b),(a,b))
    F(GetUINT64,(REFGUID a,UINT64*b),(a,b))
    F(GetDouble,(REFGUID a,double*b),(a,b))
    F(GetGUID,(REFGUID a,GUID*b),(a,b))
    F(GetStringLength,(REFGUID a,UINT32*b),(a,b))
    F(GetString,(REFGUID a,LPWSTR b,UINT32 c,UINT32*d),(a,b,c,d))
    F(GetAllocatedString,(REFGUID a,LPWSTR*b,UINT32*c),(a,b,c))
    F(GetBlobSize,(REFGUID a,UINT32*b),(a,b))
    F(GetBlob,(REFGUID a,UINT8*b,UINT32 c,UINT32*d),(a,b,c,d))
    F(GetAllocatedBlob,(REFGUID a,UINT8**b,UINT32*c),(a,b,c))
    F(GetUnknown,(REFGUID a,REFIID b,void**c),(a,b,c))
    F(SetItem,(REFGUID a,REFPROPVARIANT b),(a,b))
    F(DeleteItem,(REFGUID a),(a))
    F(DeleteAllItems,(),())
    F(SetUINT32,(REFGUID a,UINT32 b),(a,b))
    F(SetUINT64,(REFGUID a,UINT64 b),(a,b))
    F(SetDouble,(REFGUID a,double b),(a,b))
    F(SetGUID,(REFGUID a,REFGUID b),(a,b))
    F(SetString,(REFGUID a,LPCWSTR b),(a,b))
    F(SetBlob,(REFGUID a,const UINT8*b,UINT32 c),(a,b,c))
    F(SetUnknown,(REFGUID a,IUnknown*b),(a,b))
    F(LockStore,(),())
    F(UnlockStore,(),())
    F(GetCount,(UINT32*a),(a))
    F(GetItemByIndex,(UINT32 a,GUID*b,PROPVARIANT*c),(a,b,c))
    F(CopyAllItems,(IMFAttributes*a),(a))
#undef F
};
struct ClassFactory:IClassFactory,Lifetime {
    REFS(ClassFactory)
    M QueryInterface(REFIID iid,void**out){
        if(!out)return E_POINTER;*out=nullptr;
        if(iid==IID_IUnknown||iid==IID_IClassFactory)GIVE(IClassFactory)
        return E_NOINTERFACE;
    }
    M CreateInstance(IUnknown* outer,REFIID iid,void**out){
        if(outer)return CLASS_E_NOAGGREGATION;
        auto a=new Activate;HRESULT hr=MFCreateAttributes(a->attrs.addr(),4);
        if(SUCCEEDED(hr))hr=a->QueryInterface(iid,out);
        a->Release();return hr;
    }
    M LockServer(BOOL lock){if(lock)InterlockedIncrement(&objects);else InterlockedDecrement(&objects);return S_OK;}
};
extern "C" __declspec(dllexport) M DllGetClassObject(REFCLSID id,REFIID iid,void**out){
    if(id!=sourceId)return CLASS_E_CLASSNOTAVAILABLE;
    auto f=new ClassFactory;auto hr=f->QueryInterface(iid,out);f->Release();return hr;
}
extern "C" __declspec(dllexport) M DllCanUnloadNow(){return objects?S_FALSE:S_OK;}
