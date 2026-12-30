#pragma once
#include <dxgi1_3.h>
#include <d3dcompiler.h>
#include <dwmapi.h>

static LONGLONG ticks(){
    LARGE_INTEGER q;QueryPerformanceCounter(&q);return q.QuadPart;
}
static LONGLONG frequency(){
    LARGE_INTEGER f;QueryPerformanceFrequency(&f);return f.QuadPart;
}
static const LONGLONG base=ticks(),freq=frequency();
static LONGLONG us(){
    return (ticks()-base)*1000000/freq;
}
#define TRYGPU(x) do{HRESULT result=(x);if(FAILED(result))return result;}while(0)
struct Renderer {
    Ptr<ID3D11Device> device;
    Ptr<ID3D11DeviceContext> ctx;
    Ptr<IDXGISwapChain1> swap;
    Ptr<ID3D11RenderTargetView> target;
    Ptr<ID3D11VertexShader> vertex;
    Ptr<ID3D11PixelShader> pixel;
    Ptr<ID3D11SamplerState> sampler;
    Ptr<ID3D11Buffer> uniforms;
    Ptr<ID3D11Texture2D> nv12,check;
    Ptr<ID3D11ShaderResourceView> y,uv;
    Ptr<ID3D11Query> fence;
    UINT rows=0,width=0;
    Mode m{};
    bool test=false;
    int changes=0,readbacks=0;
    DWORD lastHash=0;
    LONGLONG submitted=0,complete=0;
    HRESULT presentResult=S_OK;
    static const char* shader(){
        return R"shader(
        cbuffer Params : register(b0) {float2 factor; float2 offset;}
        struct V {float4 p:SV_Position;float2 t:TEXCOORD;};
        V vs(uint i:SV_VertexID){
            V o; float2 xy=float2((i<<1)&2,i&2);
            o.p=float4(xy*float2(2,-2)+float2(-1,1),0,1);
            o.t=offset+factor*xy; return o;
        }
        Texture2D<float> yPlane:register(t0);
        Texture2D<float2> uvPlane:register(t1);
        SamplerState linearClamp:register(s0);
        float4 ps(V v):SV_Target{
            float Y=yPlane.Sample(linearClamp,v.t);
            float2 c=uvPlane.Sample(linearClamp,v.t)-128.0/255.0;
            // Full-range BT.601 as reported by the phone's AVC stream.
            return float4(Y+1.402*c.y,Y-0.344136*c.x-0.714136*c.y,Y+1.772*c.x,1);
        })shader";
    }
    HRESULT init(HWND hwnd,Decode* decoder,bool measure){
        test=measure;m=decoder->fmt;
        if(decoder->device.p&&decoder->hwOutput){
            device.p=decoder->device.p;device->AddRef();
            device->GetImmediateContext(ctx.out());
        }else{
            TRYGPU(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,
                device.out(),nullptr,ctx.out()));
        }
        Ptr<IDXGIDevice1> dx;Ptr<IDXGIAdapter> adapter;Ptr<IDXGIFactory2> factory;
        TRYGPU(device->QueryInterface(IID_PPV_ARGS(dx.out())));
        TRYGPU(dx->GetAdapter(adapter.out()));
        TRYGPU(adapter->GetParent(IID_PPV_ARGS(factory.out())));
        dx->SetMaximumFrameLatency(1);
        DXGI_SWAP_CHAIN_DESC1 desc={};
        desc.Width=m.w;desc.Height=m.h;desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count=1;desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount=2;desc.Scaling=DXGI_SCALING_STRETCH;
        desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;desc.AlphaMode=DXGI_ALPHA_MODE_IGNORE;
        TRYGPU(factory->CreateSwapChainForHwnd(device,hwnd,&desc,nullptr,nullptr,swap.out()));
        factory->MakeWindowAssociation(hwnd,DXGI_MWA_NO_ALT_ENTER|DXGI_MWA_NO_WINDOW_CHANGES);
        Ptr<ID3D11Texture2D> back;
        TRYGPU(swap->GetBuffer(0,IID_PPV_ARGS(back.out())));
        TRYGPU(device->CreateRenderTargetView(back,nullptr,target.out()));
        Ptr<ID3DBlob> blob;
        TRYGPU(D3DCompile(shader(),strlen(shader()),nullptr,nullptr,nullptr,"vs","vs_4_0",0,0,blob.out(),nullptr));
        TRYGPU(device->CreateVertexShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,vertex.out()));
        TRYGPU(D3DCompile(shader(),strlen(shader()),nullptr,nullptr,nullptr,"ps","ps_4_0",0,0,blob.out(),nullptr));
        TRYGPU(device->CreatePixelShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,pixel.out()));
        D3D11_BUFFER_DESC bd={};bd.ByteWidth=16;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        TRYGPU(device->CreateBuffer(&bd,nullptr,uniforms.out()));
        D3D11_SAMPLER_DESC sd={};
        sd.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.ComparisonFunc=D3D11_COMPARISON_NEVER;sd.MaxLOD=D3D11_FLOAT32_MAX;
        TRYGPU(device->CreateSamplerState(&sd,sampler.out()));
        if(test){
            D3D11_QUERY_DESC query={D3D11_QUERY_EVENT,0};
            TRYGPU(device->CreateQuery(&query,fence.out()));
            D3D11_TEXTURE2D_DESC t={};
            t.Width=t.Height=32;t.MipLevels=t.ArraySize=t.SampleDesc.Count=1;
            t.Format=desc.Format;t.Usage=D3D11_USAGE_STAGING;t.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            TRYGPU(device->CreateTexture2D(&t,nullptr,check.out()));
        }
        return S_OK;
    }
    HRESULT bind(UINT w,UINT h){
        if(nv12.p&&width==w&&rows==h)return S_OK;
        D3D11_TEXTURE2D_DESC tex={};
        tex.Width=w;tex.Height=h;tex.MipLevels=tex.ArraySize=tex.SampleDesc.Count=1;
        tex.Format=DXGI_FORMAT_NV12;tex.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        TRYGPU(device->CreateTexture2D(&tex,nullptr,nv12.out()));
        D3D11_SHADER_RESOURCE_VIEW_DESC sr={};sr.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;
        sr.Texture2D.MipLevels=1;sr.Format=DXGI_FORMAT_R8_UNORM;
        TRYGPU(device->CreateShaderResourceView(nv12,&sr,y.out()));
        sr.Format=DXGI_FORMAT_R8G8_UNORM;
        TRYGPU(device->CreateShaderResourceView(nv12,&sr,uv.out()));
        width=w;rows=h;
        return S_OK;
    }
    HRESULT draw(Decode* dec,BYTE* cpu,bool verify){
        if(dec->surface.p){
            D3D11_TEXTURE2D_DESC td;dec->surface->GetDesc(&td);
            TRYGPU(bind(td.Width,td.Height));
            ctx->CopySubresourceRegion(nv12,0,0,0,0,dec->surface,dec->slice,nullptr);
            dec->surface.clear();dec->surfaceOwner.clear();
        }else{
            TRYGPU(bind(m.w,m.h));
            ctx->UpdateSubresource(nv12,0,nullptr,cpu,m.w,m.size());
        }
        float w=float(m.w)/width,h=float(m.h)/rows;
        bool flip=dec->rotate;
        float params[]={flip?-w:w,flip?-h:h,flip?w:0,flip?h:0};
        ctx->UpdateSubresource(uniforms,0,nullptr,params,0,0);
        D3D11_VIEWPORT viewport={0,0,float(m.w),float(m.h),0,1};
        ctx->RSSetViewports(1,&viewport);
        ctx->OMSetRenderTargets(1,&target.p,nullptr);
        ctx->IASetInputLayout(nullptr);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vertex,nullptr,0);
        ctx->VSSetConstantBuffers(0,1,&uniforms.p);
        ctx->PSSetShader(pixel,nullptr,0);
        ctx->PSSetSamplers(0,1,&sampler.p);
        ID3D11ShaderResourceView* views[]={y.p,uv.p};
        ctx->PSSetShaderResources(0,2,views);
        ctx->Draw(3,0);
        ID3D11ShaderResourceView* none[]={nullptr,nullptr};
        ctx->PSSetShaderResources(0,2,none);
        if(verify){
            Ptr<ID3D11Resource> back;
            target->GetResource(back.out());
            // testsrc2 has a time-varying patch in the top-left corner.
            UINT x=8,z=8;
            D3D11_BOX box={x,z,0,x+32,z+32,1};
            ctx->CopySubresourceRegion(check,0,0,0,0,back,0,&box);
        }
        if(test)ctx->End(fence);
        presentResult=swap->Present(0,DXGI_PRESENT_DO_NOT_WAIT);
        submitted=us();
        if(presentResult==DXGI_ERROR_WAS_STILL_DRAWING)return S_FALSE;
        TRYGPU(presentResult);
        if(test){
            ctx->Flush();
            HRESULT hr;
            while((hr=ctx->GetData(fence,nullptr,0,D3D11_ASYNC_GETDATA_DONOTFLUSH))==S_FALSE){
                if(us()-submitted>300000)return DXGI_ERROR_DEVICE_HUNG;
                SwitchToThread();
            }
            TRYGPU(hr);complete=us();
            if(verify){
                D3D11_MAPPED_SUBRESOURCE map={};
                TRYGPU(ctx->Map(check,0,D3D11_MAP_READ,0,&map));
                DWORD hash=0;
                for(int i=0;i<32;i++)for(int j=0;j<128;j++){
                    hash=hash*31+((BYTE*)map.pData)[i*map.RowPitch+j];
                }
                ctx->Unmap(check,0);if(readbacks&&hash!=lastHash)changes++;
                readbacks++;lastHash=hash;
            }
        }
        return S_OK;
    }
    ~Renderer(){
        if(ctx.p){ctx->ClearState();ctx->Flush();}
    }
};
#undef TRYGPU
