#pragma once
#include "Discovery.h"
#include <winhttp.h>
#include "Identity.h"
#include <stdio.h>
#include <d3d11.h>
#include <d3d10.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mftransform.h>

struct Mode {
    int w,h,fps;
    int size()const{return w*h*3/2;}
    LONGLONG ticks()const{return 10000000LL/fps;}
};
constexpr Mode modes[]={{1920,1080,30},{1280,720,30},{3840,2160,30},
    {1920,1080,24},{1280,720,24},{3840,2160,24},
    {1920,1080,15},{1280,720,15},{3840,2160,15},{1440,1080,30},{1440,1080,24},{1440,1080,15},
    {1080,1440,30},{1080,1440,24},{1080,1440,15},
    {1080,1920,30},{1080,1920,24},{1080,1920,15},
    {720,1280,30},{720,1280,24},{720,1280,15},
    {2160,2880,30},{2160,2880,24},{2160,2880,15}};
constexpr int defaultMode=9; // Native 4:3. Keep existing mode numbers stable.
constexpr int modeCount=sizeof(modes)/sizeof(modes[0]);
static int findMode(int w,int h,int fps){
    for(int i=0;i<modeCount;i++)if(w==modes[i].w&&h==modes[i].h&&fps==modes[i].fps)return i;
    return -1;
}
template<class T> struct Ptr {
    T* p=nullptr;
    Ptr()=default;
    Ptr(const Ptr&)=delete;
    ~Ptr(){clear();}
    void clear(){if(p)p->Release();p=nullptr;}
    T* operator->()const{return p;}
    operator T*()const{return p;}
    T** out(){clear();return &p;}
};
#ifdef AIR_TEST
#define DEBUGHR(h,x) fprintf(stderr,"%08lx at %s\n",(unsigned long)(h),x)
#else
#define DEBUGHR(h,x) ((void)0)
#endif
#define GO(x) do{HRESULT res=(x);if(FAILED(res)){DEBUGHR(res,#x);return res;}}while(0)

struct Decode {
    Ptr<ID3D11Device> device;
    Ptr<ID3D11DeviceContext> ctx;
    Ptr<ID3D11Texture2D> staging;
    Ptr<IMFDXGIDeviceManager> manager;
    Ptr<IMFTransform> mft;
    Mode fmt;
    bool gpu=false,hwOutput=false;
#ifdef AIR_PREVIEW
    // Hand the decoder-owned surface to the renderer for this frame only.
    Ptr<IMFSample> surfaceOwner;
    Ptr<ID3D11Texture2D> surface;
    UINT slice=0;
    bool rotate=false;
#endif
    UINT32 rows=0,stride=0;
    LONGLONG outputPts=0,lastDelivered=0,bestOffset=MAXLONGLONG;
    int catchUp=0;
    void beginRead(){
        // Only catch up when the consumer actually stopped asking for frames.
        // Do not skip on ordinary network jitter or when a camera is below target fps.
        auto gap=MFGetSystemTime()-lastDelivered;
        catchUp=lastDelivered&&gap>fmt.ticks()*3/2?(gap>12*fmt.ticks()?12:(int)(gap/fmt.ticks())):0;
    }
    HRESULT d3d(){
        GO(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
            nullptr,0,D3D11_SDK_VERSION,device.out(),nullptr,ctx.out()));
        Ptr<ID3D10Multithread> mt;
        GO(device->QueryInterface(IID_PPV_ARGS(mt.out())));
        mt->SetMultithreadProtected(TRUE);
        UINT token;
        GO(MFCreateDXGIDeviceManager(&token,manager.out()));
        GO(manager->ResetDevice(device,token));
        GO(mft->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER,(ULONG_PTR)manager.p));
        gpu=true;return S_OK;
    }
    HRESULT init(Mode m,bool useGPU){
        fmt=m;
        const GUID decoder={0x62ce7e72,0x4c71,0x4d20,{0xb1,0x5d,0x45,0x28,0x31,0xa8,0x7d,0x9d}};
        GO(CoCreateInstance(decoder,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(mft.out())));
        Ptr<IMFAttributes> att;
        if(SUCCEEDED(mft->GetAttributes(att.out())))att->SetUINT32(MF_LOW_LATENCY,TRUE);
        if(useGPU)d3d();
        Ptr<IMFMediaType> in;
        GO(MFCreateMediaType(in.out()));
        GO(in->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video));
        GO(in->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_H264));
        GO(in->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive));
        GO(MFSetAttributeSize(in,MF_MT_FRAME_SIZE,m.w,m.h));
        GO(MFSetAttributeRatio(in,MF_MT_FRAME_RATE,m.fps,1));
        GO(mft->SetInputType(0,in,0));GO(outputType());
        GO(mft->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING,0));
        GO(mft->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM,0));return S_OK;
    }
    HRESULT outputType(){
        Ptr<IMFMediaType> t;
        for(int i=0;i<32;i++){
            GO(mft->GetOutputAvailableType(0,i,t.out()));
            GUID kind;
            GO(t->GetGUID(MF_MT_SUBTYPE,&kind));
            if(kind!=MFVideoFormat_NV12)continue;
            UINT32 w,h;
            GO(MFGetAttributeSize(t,MF_MT_FRAME_SIZE,&w,&h));
            // H.264 decoders can report the aligned width (1088 for 1080).
            if((w!=fmt.w&&w!=((fmt.w+15)&~15))||h<fmt.h||h>fmt.h+63)return MF_E_INVALIDMEDIATYPE;
            rows=h;stride=w;
            t->GetUINT32(MF_MT_DEFAULT_STRIDE,&stride);
            if(stride<w||stride>8192)return MF_E_INVALIDMEDIATYPE;
            staging.clear();
            return mft->SetOutputType(0,t,0);
        }
        return MF_E_INVALIDMEDIATYPE;
    }
    void copy(BYTE* dst,const BYTE* src,UINT pitch,UINT height,bool flip){
        const int w=fmt.w,h=fmt.h;
        for(int y=0;y<h+h/2;y++){
            int r=y<h?(flip?h-1-y:y):(height+(flip?h+h/2-1-y:y-h));
            auto row=src+r*pitch;
            if(!flip)memcpy(dst,row,w);
            else if(y<h)for(int x=0;x<w;x++)dst[x]=row[w-1-x];
            else for(int x=0;x<w;x+=2){dst[x]=row[w-2-x];dst[x+1]=row[w-1-x];}
            dst+=w;
        }
    }
    HRESULT image(IMFSample* s,BYTE* dst,bool flip){
#ifdef AIR_PREVIEW
        surface.clear();surfaceOwner.clear();rotate=false;
#endif
        Ptr<IMFMediaBuffer> b;
        GO(s->GetBufferByIndex(0,b.out()));
        Ptr<IMFDXGIBuffer> dx;
        if(gpu&&SUCCEEDED(b->QueryInterface(IID_PPV_ARGS(dx.out())))){
            Ptr<ID3D11Texture2D> tex;
            GO(dx->GetResource(IID_PPV_ARGS(tex.out())));
            UINT index;GO(dx->GetSubresourceIndex(&index));
            D3D11_TEXTURE2D_DESC d;tex->GetDesc(&d);
            if(d.Format!=DXGI_FORMAT_NV12||d.Width<fmt.w||d.Height<fmt.h||d.Height>fmt.h+128)return E_FAIL;
#ifdef AIR_PREVIEW
            s->AddRef();surfaceOwner.p=s;
            surface.p=tex.p;tex.p=nullptr;slice=index;rotate=flip;
            hwOutput=true;return S_OK;
#else
            if(!staging.p){
                d.MipLevels=d.ArraySize=1;d.Usage=D3D11_USAGE_STAGING;
                d.BindFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;d.MiscFlags=0;
                GO(device->CreateTexture2D(&d,nullptr,staging.out()));
            }
            ctx->CopySubresourceRegion(staging,0,0,0,0,tex,index,nullptr);
            D3D11_MAPPED_SUBRESOURCE map;
            GO(ctx->Map(staging,0,D3D11_MAP_READ,0,&map));
            copy(dst,(BYTE*)map.pData,map.RowPitch,d.Height,flip);
            ctx->Unmap(staging,0);hwOutput=true;return S_OK;
#endif
        }
        BYTE* pixels;DWORD len;
        GO(b->Lock(&pixels,nullptr,&len));
        bool valid=len>=stride*rows*3/2;
        if(valid)copy(dst,pixels,stride,rows,flip);
        b->Unlock();return valid?S_OK:E_FAIL;
    }
    HRESULT output(BYTE* dst,bool flip){
        for(int n=0;n<4;n++){
            MFT_OUTPUT_STREAM_INFO info={};
            GO(mft->GetOutputStreamInfo(0,&info));
            MFT_OUTPUT_DATA_BUFFER db={};
            Ptr<IMFSample> s;
            if(!(info.dwFlags&MFT_OUTPUT_STREAM_PROVIDES_SAMPLES)){
                Ptr<IMFMediaBuffer> b;
                if(info.cbSize>64000000)return E_FAIL;
                GO(MFCreateMemoryBuffer(info.cbSize,b.out()));GO(MFCreateSample(s.out()));
                GO(s->AddBuffer(b));db.pSample=s;
            }
            DWORD flags=0;
            HRESULT hr=mft->ProcessOutput(0,1,&db,&flags);
            if(db.pEvents)db.pEvents->Release();
            if(!s.p)s.p=db.pSample;
            if(hr==MF_E_TRANSFORM_STREAM_CHANGE){GO(outputType());continue;}
            if(hr==MF_E_TRANSFORM_NEED_MORE_INPUT)return S_FALSE;
            GO(hr);
            if(!s.p)return S_FALSE;
            if(SUCCEEDED(s->GetSampleTime(&outputPts))){
                LONGLONG offset=MFGetSystemTime()-outputPts;
                if(offset<bestOffset||offset-bestOffset>20000000LL)bestOffset=offset;
                // The offset includes two different clocks. Only its change matters.
                // Decode every reference frame, omit stale GPU readbacks and delivery.
                if(catchUp>0&&offset-bestOffset>fmt.ticks()*5/4){--catchUp;return S_FALSE;}
                if(offset-bestOffset>fmt.ticks()*5/4)bestOffset+=fmt.ticks()/60;
            }
            HRESULT copied=image(s,dst,flip);
            lastDelivered=MFGetSystemTime();
            return copied;
        }
        return E_FAIL;
    }
    HRESULT push(IMFMediaBuffer* b,int flags,BYTE* dst,LONGLONG pts){
        Ptr<IMFSample> s;
        GO(MFCreateSample(s.out()));GO(s->AddBuffer(b));
        GO(s->SetSampleTime(pts));GO(s->SetSampleDuration(fmt.ticks()));
        if(flags&1)s->SetUINT32(MFSampleExtension_CleanPoint,TRUE);
        GO(mft->ProcessInput(0,s,0));
        return output(dst,(flags&2)!=0);
    }
    ~Decode(){if(mft.p)mft->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH,0);}
};

struct Phone {
#if defined(AIR_TEST) || defined(AIR_PREVIEW)
    LONGLONG inputPts=0,received=0,encoded=0,sent=0;
    const wchar_t* profile=L"";
#endif
    HINTERNET session=nullptr,conn=nullptr,live=nullptr;
    Decode* decode=nullptr;
    bool tryGPU=true,enroll=false,automatic=false,invalidated=false;
    ULONGLONG checkedAt=0;
    ULONGLONG joinUntil=0;
    ULONGLONG retry=0;
    air::Endpoint endpoint;
    air::Identity identity;
    char pin[65]={};
    HANDLE beat=nullptr,stopBeat=nullptr;
    LONGLONG exchangeStart=0;
    Phone(){
        session=WinHttpOpen(L"AirLens/3",WINHTTP_ACCESS_TYPE_NO_PROXY,nullptr,nullptr,0);
        if(session)WinHttpSetTimeouts(session,600,900,1000,3600);
        if(endpoint.ready)memcpy(pin,endpoint.expected,65);
    }
    void disconnect(){
        if(conn)WinHttpCloseHandle(conn);
        conn=nullptr;
    }
    bool connect(){
        if(!session||(!enroll&&!endpoint.ready))return false;
        if(conn)return true;
        air::Endpoint candidate=endpoint;
        if(!air::discover(candidate,enroll&&!*candidate.id)&&!*candidate.ip)return false;
        conn=WinHttpConnect(session,candidate.ip,18881,0);
        if(!conn)return false;
        BYTE id[38]={};
        if(fetch(L"/identity",id,37)!=36||!air::Endpoint::valid((char*)id)||
           (*candidate.id&&strcmp((char*)id,candidate.id))){disconnect();return false;}
        memcpy(candidate.id,id,37);endpoint=candidate;return true;
    }
    bool join(){
        // Only the unbound native camera requests enrollment, on its first sample.
        if(!endpoint.empty||!identity.open()||(joinUntil&&GetTickCount64()>=joinUntil))return false;
        enroll=true;
        if(!connect()){if(!joinUntil)pin[0]=0;return false;}
        if(!joinUntil)joinUntil=GetTickCount64()+49000;
        wchar_t machine[128]={};DWORD n=128;
        if(!GetComputerNameW(machine,&n))return false;
        char utf[128],name[257];int count=WideCharToMultiByte(CP_UTF8,0,machine,-1,utf,128,nullptr,nullptr);
        if(count<2)return false;
#ifdef AIR_PAIR_TEST
        strcat(utf,"-TEST");count+=5;
#endif
        air::hex((BYTE*)utf,count-1,name);
        wchar_t path[280];swprintf(path,280,L"/join/%hs",name);
        BYTE answer[4]={};
        if(fetch(path,answer,3)!=2||strcmp((char*)answer,"ok")||!endpoint.bind(pin))return false;
        enroll=false;
        return true;
    }
    static DWORD WINAPI pulse(void* arg){
        Phone* p=(Phone*)arg;
        Phone client;client.endpoint=p->endpoint;
        memcpy(client.pin,p->pin,65);
        client.conn=WinHttpConnect(client.session,client.endpoint.ip,18881,0);
        while(WaitForSingleObject(p->stopBeat,15000)==WAIT_TIMEOUT){
            BYTE out[8]={};
            if(!client.fetch(L"/heartbeat",out,7))client.disconnect();
        }
        return 0;
    }
    void reset(){
        if(beat){SetEvent(stopBeat);WaitForSingleObject(beat,INFINITE);CloseHandle(beat);beat=nullptr;}
        if(stopBeat){CloseHandle(stopBeat);stopBeat=nullptr;}
        if(live)WinHttpCloseHandle(live);
        live=nullptr;delete decode;decode=nullptr;
    }
    ~Phone(){reset();disconnect();if(session)WinHttpCloseHandle(session);}
    HINTERNET request(const wchar_t* path){
        if(!connect())return nullptr;
        wchar_t header[480]=L"X-AirLens: 3\r\n";
        if(wcscmp(path,L"/identity")&&wcscmp(path,L"/nonce")){
            BYTE nonce[65]={};
            if(!pin[0]||fetch(L"/nonce",nonce,64)!=64||!identity.proof(pin,(char*)nonce,path,header))return nullptr;
        }
        HINTERNET h=WinHttpOpenRequest(conn,L"POST",path,nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE|WINHTTP_FLAG_BYPASS_PROXY_CACHE);
        if(!h)return nullptr;
        DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(h,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof(policy));
        DWORD security=SECURITY_FLAG_IGNORE_UNKNOWN_CA|SECURITY_FLAG_IGNORE_CERT_CN_INVALID;
        WinHttpSetOption(h,WINHTTP_OPTION_SECURITY_FLAGS,&security,sizeof(security));
        DWORD code=0,n=sizeof(code);
        exchangeStart=MFGetSystemTime();
        if(WinHttpSendRequest(h,header,-1,nullptr,0,0,0)&&WinHttpReceiveResponse(h,nullptr)
          &&air::certificate(h,pin,enroll)
          &&WinHttpQueryHeaders(h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&code,&n,nullptr)){
            if(code==200)return h;
            if(code==410&&endpoint.ready&&!invalidated){
                endpoint.release();invalidated=true;
            }
        }
        WinHttpCloseHandle(h);return nullptr;
    }
    DWORD fetch(const wchar_t* path,BYTE* out,DWORD capacity){
        auto h=request(path);if(!h)return 0;
        DWORD got=0,chunk;
        while(got<capacity&&WinHttpReadData(h,out+got,capacity-got,&chunk)&&chunk)got+=chunk;
        WinHttpCloseHandle(h);return got;
    }
    bool exact(BYTE* data,DWORD n){
        DWORD count;
        while(n){
            if(!WinHttpReadData(live,data,n,&count)||!count)return false;
            data+=count;n-=count;
        }
        return true;
    }
    bool frame(Mode m,BYTE* dst,HANDLE stop){
        if(invalidated)return false;
        auto now=GetTickCount64();
        if(endpoint.ready&&now>=checkedAt){
            if(!endpoint.current()){invalidated=true;return false;}
            checkedAt=now+1000;
        }
        if(!live){
            if(!endpoint.ready&&(!automatic||!join()))return false;
            if(!connect())return false;
            wchar_t path[128];swprintf(path,128,L"/live/%d/%d/%d",m.w,m.h,m.fps);
#if defined(AIR_PREVIEW) || defined(AIR_TEST)
            if(*profile){wcscat(path,L"/");wcscat(path,profile);}
#endif
            live=request(path);if(!live)return false;
            stopBeat=CreateEventW(nullptr,TRUE,FALSE,nullptr);
            if(!stopBeat||!(beat=CreateThread(nullptr,0,pulse,this,0,nullptr)))return false;
            decode=new Decode;
            if(FAILED(decode->init(m,tryGPU))){tryGPU=false;return false;}
        }
        decode->beginRead();
        for(int i=0;i<36&&(!stop||WaitForSingleObject(stop,0)==WAIT_TIMEOUT);i++){
            DWORD len,flags;ULONGLONG pts;
            {
                DWORD head[4];if(!exact((BYTE*)head,16))return false;
                len=_byteswap_ulong(head[0]);flags=_byteswap_ulong(head[1]);
                pts=((ULONGLONG)_byteswap_ulong(head[2])<<32)|_byteswap_ulong(head[3]);
#if defined(AIR_TEST) || defined(AIR_PREVIEW)
                if(flags&4){
                    ULONGLONG times[2];if(!exact((BYTE*)times,16))return false;
                    encoded=_byteswap_uint64(times[0])*10;sent=_byteswap_uint64(times[1])*10;
                    flags&=~4;
                }
#endif
            }
            if(!len||len>4194304||flags>3)return false;
            Ptr<IMFMediaBuffer> b;BYTE* data;
            if(FAILED(MFCreateMemoryBuffer(len,b.out()))||FAILED(b->Lock(&data,nullptr,nullptr)))return false;
            bool ok=exact(data,len);
            b->Unlock();if(!ok)return false;
            b->SetCurrentLength(len);

#if defined(AIR_TEST) || defined(AIR_PREVIEW)
            inputPts=pts*10;received=MFGetSystemTime();
#endif
            HRESULT hr=decode->push(b,flags,dst,(LONGLONG)(pts*10));
            if(hr==S_OK)return true;
            if(FAILED(hr)){tryGPU=false;return false;}
        }
        return false;
    }
    bool read(Mode m,BYTE* dst,HANDLE stop=nullptr){
        if(GetTickCount64()<retry)return false;
        if(frame(m,dst,stop))return true;
        reset();disconnect();retry=GetTickCount64()+450;return false;
    }
};
#undef GO
