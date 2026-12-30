#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <stdio.h>

// Active discovery only while connecting. No long-lived listener or firewall rule.
namespace air {
struct Endpoint {
    wchar_t ip[32]={};
    char id[37]={};
    char expected[65]={};
    bool ready=false,empty=false;
#ifdef AIR_PAIR_TEST
    inline static char isolated[104]="none";
#else
    static constexpr const char* path="Software\\AirLens\\Connection";
    static HKEY root(){return HKEY_LOCAL_MACHINE;}
#endif
    Endpoint(){
        char data[104]={};DWORD n=sizeof(data);
#ifdef AIR_PAIR_TEST
        memcpy(data,isolated,sizeof(data));n=(DWORD)strlen(data)+1;
#else
        if(RegGetValueA(root(),path,"Binding",RRF_RT_REG_SZ,nullptr,data,&n))return;
#endif
        if(n==5&&!strcmp(data,"none")){empty=true;return;}
        if(n!=102||data[36]!='|')return;
        memcpy(id,data,36);memcpy(expected,data+37,65);
        ready=valid(id)&&strspn(expected,"0123456789abcdef")==64;
    }
    bool current()const{
        Endpoint other;
        return ready&&other.ready&&!strcmp(id,other.id)&&!strcmp(expected,other.expected);
    }
    bool write(const char* data)const{
#ifdef AIR_PAIR_TEST
        if(strlen(data)>=sizeof(isolated))return false;
        strcpy(isolated,data);return true;
#else
        HKEY key;
        if(RegOpenKeyExA(root(),path,0,KEY_SET_VALUE|KEY_WOW64_64KEY,&key))return false;
        bool ok=!RegSetValueExA(key,"Binding",0,REG_SZ,(const BYTE*)data,(DWORD)strlen(data)+1);
        RegCloseKey(key);return ok;
#endif
    }
    bool bind(const char* pin){
        if(!empty||!valid(id)||strlen(pin)!=64||!Endpoint().empty)return false;
        char data[102];snprintf(data,sizeof(data),"%s|%s",id,pin);
        if(!write(data))return false;
        memcpy(expected,pin,65);ready=true;empty=false;
        return current();
    }
    bool release()const{return current()&&write("none");}
    static bool valid(const char* s){
        if(strlen(s)!=36)return false;
        for(int i=0;i<36;i++){
            if(i==8||i==13||i==18||i==23){if(s[i]!='-')return false;}
            else if(!strchr("0123456789abcdef",s[i]))return false;
        }
        return true;
    }
};
struct Network {
    WSADATA wsa;
    bool ready=WSAStartup(MAKEWORD(2,2),&wsa)==0;
    SOCKET sock=INVALID_SOCKET;
    ~Network(){if(sock!=INVALID_SOCKET)closesocket(sock);if(ready)WSACleanup();}
};
inline bool privateLAN(DWORD addr){
    DWORD host=ntohl(addr);
    return (host>>24)==10||(host>>20)==0xac1||(host>>16)==0xc0a8||(host>>16)==0xa9fe;
}
inline bool discover(Endpoint& endpoint,bool unbound=false){
    Network net;
    if(!net.ready)return false;
    SOCKET s=net.sock=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(s==INVALID_SOCKET)return false;
    BOOL enable=TRUE;
    setsockopt(s,SOL_SOCKET,SO_BROADCAST,(char*)&enable,sizeof(enable));
    DWORD ttl=1;
    setsockopt(s,IPPROTO_IP,IP_MULTICAST_TTL,(char*)&ttl,sizeof(ttl));
    GUID guid;
    if(FAILED(CoCreateGuid(&guid)))return false;
    char query[48]="AIRLENS/1 ";
    for(int i=0;i<16;i++)sprintf(query+10+2*i,"%02x",((BYTE*)&guid)[i]);
    ULONG bytes=0;
    if(GetIpAddrTable(nullptr,&bytes,FALSE)!=ERROR_INSUFFICIENT_BUFFER||!bytes)return false;
    auto table=(MIB_IPADDRTABLE*)malloc(bytes);
    if(!table)return false;
    if(GetIpAddrTable(table,&bytes,FALSE)){free(table);return false;}
    in_addr hint={};
    InetPtonW(AF_INET,endpoint.ip,&hint);
    sockaddr_in dst={};dst.sin_family=AF_INET;dst.sin_port=htons(18882);
    auto send=[&](DWORD addr){
        dst.sin_addr.s_addr=addr;
        sendto(s,query,42,0,(sockaddr*)&dst,sizeof(dst));
    };
    DWORD chosen=0;
    char found[37]={};
    bool ambiguous=false,priority=false;
    for(int pass=0;pass<2&&!chosen;pass++){
        bool any=false;
        for(DWORD i=0;i<table->dwNumEntries;i++){
            auto& row=table->table[i];
            if(!privateLAN(row.dwAddr)||!row.dwMask||ntohl(~row.dwMask)<3)continue;
            any=true;
            if(hint.s_addr&&((hint.s_addr^row.dwAddr)&row.dwMask)==0)send(hint.s_addr);
            send(row.dwAddr|~row.dwMask);
            if(!setsockopt(s,IPPROTO_IP,IP_MULTICAST_IF,(char*)&row.dwAddr,4))send(htonl(0xefffbc51));
        }
        if(!any)break;
        ULONGLONG end=GetTickCount64()+360;
        while(true){
            auto now=GetTickCount64();if(now>=end)break;
            timeval timeout={0,(long)((end-now)*1000)};
            fd_set r;FD_ZERO(&r);FD_SET(s,&r);
            if(select(0,&r,nullptr,nullptr,&timeout)<=0)break;
            char buf[96]={};sockaddr_in from={};int len=sizeof(from);
            int n=recvfrom(s,buf,sizeof(buf),0,(sockaddr*)&from,&len);
            DWORD ip=from.sin_addr.s_addr;
            bool picked=n==81&&buf[79]==' '&&buf[80]=='1';
            if(picked)buf[79]=0;
            if((n!=79&&!picked)||from.sin_port!=dst.sin_port||!privateLAN(ip)||memcmp(buf,query,42)||
               buf[42]!=' '||!Endpoint::valid(buf+43))continue;
            if(*endpoint.id&&strcmp(endpoint.id,buf+43))continue;
            bool local=false;
            for(DWORD i=0;i<table->dwNumEntries;i++){
                auto& row=table->table[i];
                if(row.dwMask&&((ip^row.dwAddr)&row.dwMask)==0&&privateLAN(row.dwAddr))local=true;
            }
            if(!local)continue;
            if(unbound&&priority&&!picked)continue;
            if(unbound&&picked&&!priority){chosen=0;ambiguous=false;priority=true;}
            if(chosen&&(chosen!=ip||strcmp(found,buf+43)))ambiguous=true;
            chosen=ip;memcpy(found,buf+43,37);
            if(!unbound&&(ip==hint.s_addr||*endpoint.id)){ambiguous=false;break;}
        }
    }
    free(table);
    if(!chosen||ambiguous)return false;
    in_addr addr;addr.s_addr=chosen;
    if(!InetNtopW(AF_INET,&addr,endpoint.ip,32))return false;
    memcpy(endpoint.id,found,37);
    return true;
}
}
