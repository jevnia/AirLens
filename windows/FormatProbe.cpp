#define WIN32_LEAN_AND_MEAN
#define AIR_TEST
#include <windows.h>
#include <initguid.h>
#include "Phone.h"
void* operator new(size_t n){return HeapAlloc(GetProcessHeap(),HEAP_GENERATE_EXCEPTIONS,n);}
void operator delete(void* p) noexcept {if(p)HeapFree(GetProcessHeap(),0,p);}
#include "Capture.h"
static HRESULT measure(int kind, Mode m){
    Phone phone;BYTE s[512]={};
    if(!phone.fetch(L"/status",s,511)||strncmp((const char*)s,"idle ",5))return E_ACCESSDENIED;

    MediaCapture mf;
    HANDLE stop=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if(kind==0){CHECKHR(mf.open(m));}
    static BYTE image[3840*2160*3/2];
    int n=0,changes=0,left=m.w,right=-1,top=m.h,bottom=-1;
    DWORD last=0; ULONGLONG start=0;
    for(int i=0;i<180&&n<90;i++){
        HRESULT hr=kind==2?(phone.read(m,image,stop)?S_OK:E_FAIL):mf.read(image,m);
        if(hr==S_FALSE)continue;
        CHECKHR(hr);
        if(n==0)start=GetTickCount64();
        DWORD hash=0;
        for(int j=0;j<m.w*m.h;j+=97)hash=hash*31+image[j];
        if(n&&last!=hash)changes++;last=hash;n++;
        if(n==90){
            for(int y=0;y<m.h;y++){
                int lo=255,hi=0;
                for(int x=4;x<m.w-4;x+=5){int v=image[y*m.w+x]; if(v<lo)lo=v;if(v>hi)hi=v;}
                if(hi-lo>26){if(y<top)top=y;bottom=y;}
            }
            for(int x=0;x<m.w;x++){
                int lo=255,hi=0;
                for(int y=4;y<m.h-4;y+=5){int v=image[y*m.w+x]; if(v<lo)lo=v;if(v>hi)hi=v;}
                if(hi-lo>26){if(x<left)left=x;right=x;}
            }
        }
    }
    CloseHandle(stop);
    printf("%s NV12 %dx%d@%d frames=%d changes=%d fps=%.2f active=(%d,%d) %dx%d\n",
        kind==2?"Direct":"MF",m.w,m.h,m.fps,n,changes,(n-1)*1000./(GetTickCount64()-start+1),left,top,right-left+1,bottom-top+1);
    return (n==90&&changes>75&&right>left&&bottom>top)?S_OK:E_FAIL;
}
int main(int argc,char** argv){
    if(argc<3)return 5;
    int kind=atoi(argv[1]);
    if(kind!=0&&kind!=2)return 5;
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);MFStartup(MF_VERSION);
    for(int k=2;k<argc;k++){
        int index=atoi(argv[k]);if(index<0||index>=modeCount)return 6;
        auto hr=measure(kind,modes[index]);
        if(FAILED(hr)){printf("hr %08lx on %ld\n",hr,errorLine);return 1;}
        Sleep(1200);
    }
    MFShutdown();CoUninitialize();
}
