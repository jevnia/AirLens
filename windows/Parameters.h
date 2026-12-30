#pragma once
// CameraControlProperty and KSPROPERTY_CAMERACONTROL share these IDs and flags.
struct Parameter {
    long lo,hi,step,def,caps,value,flags;
    static const wchar_t* name(long id){
        return id==2?L"roll":id==3?L"zoom":id==4?L"exposure":id==6?L"focus":nullptr;
    }
    HRESULT query(long id,long v=0,long f=0,bool set=false){
        if(!name(id))return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        if(set&&f!=1&&f!=2)return E_INVALIDARG;
        wchar_t path[96];
        if(set)swprintf(path,96,L"/param/%ls/%ld/%ld",name(id),v,f);
        else swprintf(path,96,L"/param/%ls",name(id));
        Phone phone;BYTE data[128]={};
        if(!phone.fetch(path,data,127))return HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED);
        if(!strcmp((char*)data,"invalid"))return E_INVALIDARG;
        if(sscanf((char*)data,"%ld %ld %ld %ld %ld %ld %ld",&lo,&hi,&step,&def,&caps,&value,&flags)!=7)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        return S_OK;
    }
};
