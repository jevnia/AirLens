#define WIN32_LEAN_AND_MEAN
#define AIR_TEST
#include <windows.h>
#include <initguid.h>
#include "Phone.h"
void* operator new(size_t n){return HeapAlloc(GetProcessHeap(),HEAP_GENERATE_EXCEPTIONS,n);}
void operator delete(void* p) noexcept {if(p)HeapFree(GetProcessHeap(),0,p);}
static int compare(const void* x,const void* y){auto a=*(const LONGLONG*)x,b=*(const LONGLONG*)y;return (a>b)-(a<b);}
int main(int argc,char**argv){
    if(argc==2&&!strcmp(argv[1],"lease")){
        // One authenticated stream with intentionally no heartbeat. Read and discard until expiry.
        CoInitializeEx(nullptr,COINIT_MULTITHREADED);MFStartup(MF_VERSION);
        Phone p;BYTE status[512]={};
        if(!p.fetch(L"/status",status,511)||strncmp((char*)status,"idle ",5))return 3;
        p.live=p.request(L"/live/1440/1080/30");
        if(!p.live)return 4;
        ULONGLONG start=GetTickCount64(),elapsed=0;int frames=0;
        while((elapsed=GetTickCount64()-start)<66000){
            DWORD head[4];
            if(!p.exact((BYTE*)head,16))break;
            DWORD size=_byteswap_ulong(head[0]);
            if(!size||size>4194304)return 5;
            BYTE block[16384];bool ok=true;
            while(size){
                DWORD n=size<sizeof(block)?size:sizeof(block);
                if(!p.exact(block,n)){ok=false;break;}
                size-=n;
            }
            if(!ok)break;
            ++frames;
        }
        p.reset();Sleep(900);memset(status,0,sizeof(status));
        bool idle=p.fetch(L"/status",status,511)&&!strncmp((char*)status,"idle ",5);
        printf("no heartbeat: disconnect=%llu ms frames=%d paired=%d\n",elapsed,frames,idle);
        return elapsed>=58500&&elapsed<63000&&idle&&frames>100?0:6;
    }
    if(argc==2&&!strcmp(argv[1],"wrong-id")){
        Phone p;p.endpoint.ip[0]=0;
        if(!air::discover(p.endpoint))return 5;
        p.endpoint.id[0]=p.endpoint.id[0]=='0'?'1':'0';
        if(p.connect())return 7;
        puts("Different device ID rejected");return 0;
    }
    if(argc==2&&!strcmp(argv[1],"discover")){
        air::Endpoint ep;ep.ip[0]=0;
        auto start=GetTickCount64();
        if(!air::discover(ep))return 5;
        Phone p;p.endpoint=ep;
        if(!p.connect())return 6;
        printf("UDP discovery + HTTP identity OK %ls (%llu ms)\n",ep.ip,GetTickCount64()-start);return 0;
    }
    if(argc<3||argc>4)return 1;
    int i=atoi(argv[1]),n=atoi(argv[2]);if(i<0||i>=modeCount||n<2)return 1;
    Mode m=modes[i];
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);MFStartup(MF_VERSION);
    Phone phone;if(getenv("AIRLENS_TEST_AUTO"))phone.endpoint.ip[0]=0;
    auto data=(BYTE*)malloc(m.size());LONGLONG start=0;
    bool stall=argc==4&&!strcmp(argv[3],"stall");
    if(stall)phone.profile=L"trace";
    bool paced=argc==4&&!strcmp(argv[3],"paced");
    wchar_t profile[48]={};
    if(argc==4&&!paced&&!stall){
        if(!MultiByteToWideChar(CP_UTF8,0,argv[3],-1,profile,48))return 1;
        phone.profile=profile;
    }
    if(n>5000)return 1;
    BYTE idle[256]={};
    if(!phone.fetch(L"/status",idle,255)||strncmp((char*)idle,"idle",4)){printf("Device busy or offline\n");return 3;}
    LONGLONG delta=0,rtt=MAXLONGLONG;
    for(int k=0;k<12;k++){
        BYTE clock[64]={};auto t0=MFGetSystemTime();
        if(!phone.fetch(L"/clock",clock,63))return 4;
        auto t1=MFGetSystemTime();t0=phone.exchangeStart;
        if(t1-t0<rtt){rtt=t1-t0;delta=(t0+t1)/2-atoll((char*)clock)*10;}
    }
    LONGLONG last=0;
    static LONGLONG lat[7][5000];int count=0,under=0;
    long mean=0,prev=0,changes=0;
    for(int j=0;j<n;j++){
        if(stall&&j)Sleep(j==60?280:30);
        if(!phone.read(m,data)){
            printf("read failed at frame %d err=%lu\n",j,GetLastError());return 2;
        }
        auto delay=(last+m.ticks()-MFGetSystemTime())/10000;
        if(paced&&delay>0&&delay<500)Sleep((DWORD)delay);
        last=MFGetSystemTime();
        if(j>=10){
            lat[0][count]=(last-delta-phone.decode->outputPts)/10;
            lat[1][count]=(phone.received-delta-phone.inputPts)/10;
            lat[2][count]=(phone.inputPts-phone.decode->outputPts)/10;
            lat[3][count]=(last-phone.received)/10;
            lat[4][count]=(phone.encoded-phone.inputPts)/10;
            lat[5][count]=(phone.sent-phone.encoded)/10;
            lat[6][count]=(phone.received-delta-phone.sent)/10;
            if(stall&&(j==60||j==61||j==65||j==80||j==110))
                printf("frame %d delay %.1f ms\n",j,lat[0][count]/1000.);
            if(lat[0][count]<100000)under++;
            count++;
        }
        if(j==0)start=last;
        long sum=0;for(int p=0;p<m.w*m.h;p+=256)sum+=data[p];
        mean=sum/(m.w*m.h/256);changes+=prev!=sum;prev=sum;
    }
    printf("transport=AirLens/3\n");
    printf("%dx%d@%d frames=%d fps=%.2f D3D11=%d Y=%ld changes=%ld\n",m.w,m.h,m.fps,n,10000000.0*(n-1)/(last-start),phone.decode->hwOutput,mean,changes);
    BYTE status[256]={};phone.fetch(L"/status",status,255);printf("%s\n",status);
    const char* stage[]={"total","throughRx","reorder","decode","capture+encode","queue","transport"};
    if(count){
        printf("RTT=%.2fms under100=%d/%d\n",rtt/10000.0,under,count);
        for(int k=0;k<(phone.encoded?7:4);k++){
            auto v=lat[k];qsort(v,count,sizeof(*v),compare);
            printf("%s p50=%.1f p95=%.1f max=%.1f ms\n",stage[k],v[count/2]/1000.,v[count*95/100]/1000.,v[count-1]/1000.);
        }
    }
    free(data);return 0;
}
