#pragma once
#include <bcrypt.h>
#include <ncrypt.h>
#include <sddl.h>
#include <wincrypt.h>

namespace air {
inline void hex(const BYTE* data,int n,char* out){
    const char* digits="0123456789abcdef";
    for(int i=0;i<n;i++){*out++=digits[data[i]>>4];*out++=digits[data[i]&15];}
    *out=0;
}
inline bool digest(const void* p,DWORD n,BYTE* out){
    BCRYPT_ALG_HANDLE alg=nullptr;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0))return false;
    BCRYPT_HASH_HANDLE h=nullptr;
    bool ok=!BCryptCreateHash(alg,&h,nullptr,0,nullptr,0,0)&&
        !BCryptHashData(h,(PUCHAR)p,n,0)&&!BCryptFinishHash(h,out,32,0);
    if(h)BCryptDestroyHash(h);
    BCryptCloseAlgorithmProvider(alg,0);return ok;
}
struct Identity {
    NCRYPT_PROV_HANDLE provider=0;
    NCRYPT_KEY_HANDLE key=0;
    char pub[129]={};
    ~Identity(){
#ifndef AIR_PAIR_TEST
        if(key)NCryptFreeObject(key);
        if(provider)NCryptFreeObject(provider);
#endif
    }
    bool open(bool create=false){
        if(pub[0])return true;
#ifdef AIR_PAIR_TEST
        extern NCRYPT_KEY_HANDLE ephemeral;
        key=ephemeral;
        if(!key)return false;
#else
        if(!provider&&NCryptOpenStorageProvider(&provider,MS_KEY_STORAGE_PROVIDER,0))return false;
        const auto name=L"AirLens.Wireless.3";
        if(NCryptOpenKey(provider,&key,name,0,NCRYPT_MACHINE_KEY_FLAG|NCRYPT_SILENT_FLAG)){
            if(!create||NCryptCreatePersistedKey(provider,&key,NCRYPT_ECDSA_P256_ALGORITHM,name,0,NCRYPT_MACHINE_KEY_FLAG))return false;
            if(NCryptFinalizeKey(key,0))return false;
        }
        if(create){
            // The system camera lives in Frame Server (service SID). The
            // interactive Windows session can sign too. No private-key export.
            PSECURITY_DESCRIPTOR sd=nullptr;ULONG len=0;
            if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(
              L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GR;;;S-1-5-80-3915894004-2104103821-3047269622-1811662266-774708259)(A;;GR;;;IU)",SDDL_REVISION_1,&sd,&len))return false;
            auto err=NCryptSetProperty(key,NCRYPT_SECURITY_DESCR_PROPERTY,(PBYTE)sd,len,DACL_SECURITY_INFORMATION);
            LocalFree(sd);if(err)return false;
        }
#endif
        BYTE data[sizeof(BCRYPT_ECCKEY_BLOB)+64];DWORD n=0;
        if(NCryptExportKey(key,0,BCRYPT_ECCPUBLIC_BLOB,nullptr,data,sizeof(data),&n,0)||n!=sizeof(data))return false;
        hex(data+sizeof(BCRYPT_ECCKEY_BLOB),64,pub);return true;
    }
    bool proof(const char* pin,const char* nonce,const wchar_t* path,wchar_t* header){
        if(!open()||wcslen(path)>280||strlen(nonce)!=64||strlen(pin)!=64)return false;
        char text[512],signature[129];
        int n=snprintf(text,sizeof(text),"AirLens3\n%s\n%s\n%ls",pin,nonce,path);
        BYTE hash[32],raw[64];DWORD size=0;
        if(n<0||n>=sizeof(text)||!digest(text,n,hash)||
           NCryptSignHash(key,nullptr,hash,32,raw,64,&size,NCRYPT_SILENT_FLAG)||size!=64)return false;
        hex(raw,64,signature);
        return swprintf(header,480,L"X-AirLens: 3\r\nX-AirLens-Proof: %hs %hs %hs\r\n",pub,nonce,signature)>0;
    }
};
inline bool certificate(HINTERNET h,char* pin,bool enroll){
    PCCERT_CONTEXT cert=nullptr;DWORD n=sizeof(cert);
    if(!WinHttpQueryOption(h,WINHTTP_OPTION_SERVER_CERT_CONTEXT,&cert,&n)||!cert)return false;
    BYTE sha[32];bool ok=digest(cert->pbCertEncoded,cert->cbCertEncoded,sha);
    CertFreeCertificateContext(cert);
    if(!ok)return false;
    char observed[65];hex(sha,32,observed);
    if(!*pin&&enroll)memcpy(pin,observed,65);
    return !strcmp(observed,pin);
}
}
