package com.local.airlens;

import android.graphics.Rect;
import android.hardware.camera2.*;
import android.util.Range;
import static android.hardware.camera2.CameraCharacteristics.*;

final class LensControls extends CameraCaptureSession.CaptureCallback {
    final MainActivity app;
    int zoomMM=0,focusMM=0,shutter=0,white=1;
    int measuredFocus,measuredShutter=-7,iso=200;
    LensControls(MainActivity activity){app=activity;}
    void reset(){zoomMM=focusMM=shutter=measuredFocus=0;white=1;iso=200;measuredShutter=-7;}
    static boolean has(int[] modes,int v){
        if(modes!=null)for(int i:modes)if(i==v)return true;
        return false;
    }
    int base(){
        float[] f=app.caps.get(LENS_INFO_AVAILABLE_FOCAL_LENGTHS);
        return f!=null&&f.length==1?Math.round(f[0]):0;
    }
    int percent(){int b=base();return zoomMM>b&&b>0?Math.round(100f*zoomMM/b):100;}
    @Override public void onCaptureCompleted(CameraCaptureSession s,CaptureRequest r,TotalCaptureResult result){
        if(s!=app.session)return;
        Float d=result.get(CaptureResult.LENS_FOCUS_DISTANCE);
        if(d!=null)measuredFocus=d>0?Math.min(1000000,Math.round(1000/d)):1000000;
        Long t=result.get(CaptureResult.SENSOR_EXPOSURE_TIME);
        if(t!=null&&t>0)measuredShutter=(int)Math.round(Math.log(t/1e9)/Math.log(2));
        Integer gain=result.get(CaptureResult.SENSOR_SENSITIVITY);
        if(gain!=null&&shutter==0)iso=gain;
    }
    int[] range(String name){
        CameraCharacteristics c=app.caps;
        if(c==null)return null;
        boolean manual=has(c.get(REQUEST_AVAILABLE_CAPABILITIES),REQUEST_AVAILABLE_CAPABILITIES_MANUAL_SENSOR);
        if(name.equals("zoom")){
            int b=base();Float max=c.get(SCALER_AVAILABLE_MAX_DIGITAL_ZOOM);
            if(b==0||max==null||max*b<b+1)return null;
            return new int[]{b,(int)Math.floor(max*b),1,b,2,Math.max(b,zoomMM),2};
        }
        if(name.equals("focus")){
            Float m=c.get(LENS_INFO_MINIMUM_FOCUS_DISTANCE);
            Integer cal=c.get(LENS_INFO_FOCUS_DISTANCE_CALIBRATION);
            int[] af=c.get(CONTROL_AF_AVAILABLE_MODES);
            if(m==null||m<=0||!has(af,3))return null;
            boolean distance=manual&&has(af,0)&&cal!=null&&cal==LENS_INFO_FOCUS_DISTANCE_CALIBRATION_CALIBRATED;
            int lo=distance?(int)Math.ceil(1000/m):0,hi=distance?1000000:0;
            return new int[]{lo,hi,1,lo,distance?3:1,focusMM!=0?focusMM:Math.max(lo,Math.min(hi,measuredFocus)),focusMM==0?1:2};
        }
        if(name.equals("exposure")){
            Range<Long> t=c.get(SENSOR_INFO_EXPOSURE_TIME_RANGE);
            if(!manual||t==null||c.get(SENSOR_INFO_SENSITIVITY_RANGE)==null||!has(c.get(CONTROL_AE_AVAILABLE_MODES),0))return null;
            int lo=(int)Math.ceil(Math.log(t.getLower()/1e9)/Math.log(2));
            // Keep every advertised shutter period within the fastest supported frame period.
            int hi=(int)Math.floor(Math.log(Math.min(t.getUpper(),33333333L)/1e9)/Math.log(2));
            if(hi<lo)return null;
            return new int[]{lo,hi,1,Math.min(hi,Math.max(lo,-7)),3,shutter!=0?shutter:Math.min(hi,Math.max(lo,measuredShutter)),shutter==0?1:2};
        }
        if(name.equals("ev")){
            Range<Integer> r=c.get(CONTROL_AE_COMPENSATION_RANGE);
            if(r==null||r.getLower().equals(r.getUpper()))return null;
            return new int[]{r.getLower(),r.getUpper(),1,0,2,app.ev,2};
        }
        return null;
    }
    String handle(String path){
        String[] p=path.split("/");
        if(app.caps==null||p.length<3)return "unsupported";
        String name=p[2];
        boolean set=p.length==5;
        if(set&&app.session==null)return "busy";
        if(name.equals("wb")){
            int[] modes=app.caps.get(CONTROL_AWB_AVAILABLE_MODES);
            if(modes==null)return "unsupported";
            if(set){
                int v=Integer.parseInt(p[3]);
                if(v<1||!has(modes,v))return "unsupported";
                white=v;app.apply(false);
            }
            String result=""+white;
            for(int v:modes)if(v>=1)result+=" "+v;
            return result;
        }
        int[] r=range(name);
        if(r==null)return "unsupported";
        if(set){
            int v=Integer.parseInt(p[3]),flags=Integer.parseInt(p[4]);
            if((flags!=1&&flags!=2)||(flags&r[4])==0||(flags==2&&(v<r[0]||v>r[1])))return "invalid";
            switch(name){
                case "exposure":shutter=flags==1?0:v;break;
                case "zoom":zoomMM=v;break;
                case "focus":focusMM=flags==1?0:v;break;
                case "ev":if(shutter!=0)return "manual";app.ev=v;break;
            }
            app.apply(name.equals("focus")&&flags==1);
            if(app.session==null)return "failed";
            app.refresh();r=range(name);
        }
        return r[0]+" "+r[1]+" "+r[2]+" "+r[3]+" "+r[4]+" "+r[5]+" "+r[6];
    }
    void apply(CaptureRequest.Builder req,int fps){
        CameraCharacteristics c=app.caps;
        Rect region=null;
        if(zoomMM>base()){
            Rect full=c.get(SENSOR_INFO_ACTIVE_ARRAY_SIZE);
            int w=(full.width()*base()/zoomMM)&~1,h=(full.height()*base()/zoomMM)&~1;
            int x=(full.width()-w)/2,y=(full.height()-h)/2;
            region=new Rect(x,y,x+w,y+h);
        }
        req.set(CaptureRequest.SCALER_CROP_REGION,region);
        if(has(c.get(CONTROL_AWB_AVAILABLE_MODES),white))req.set(CaptureRequest.CONTROL_AWB_MODE,white);
        if(shutter!=0){
            req.set(CaptureRequest.CONTROL_AE_MODE,0);
            req.set(CaptureRequest.SENSOR_FRAME_DURATION,1000000000L/fps);
            req.set(CaptureRequest.SENSOR_EXPOSURE_TIME,Math.round(Math.scalb(1e9,shutter)));
            req.set(CaptureRequest.SENSOR_SENSITIVITY,c.get(SENSOR_INFO_SENSITIVITY_RANGE).clamp(iso));
        }else if(app.feed!=null&&app.feed.mode==2)app.shortExposure();
        else{
            req.set(CaptureRequest.CONTROL_AE_MODE,1);
            req.set(CaptureRequest.SENSOR_EXPOSURE_TIME,null);
            req.set(CaptureRequest.SENSOR_SENSITIVITY,null);
            req.set(CaptureRequest.SENSOR_FRAME_DURATION,null);
        }
        if(focusMM!=0){
            req.set(CaptureRequest.CONTROL_AF_MODE,0);
            req.set(CaptureRequest.LENS_FOCUS_DISTANCE,1000f/focusMM);
        }else req.set(CaptureRequest.LENS_FOCUS_DISTANCE,null);
    }
}
