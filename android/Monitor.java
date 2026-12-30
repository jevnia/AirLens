package com.local.airlens;

import android.media.*;
import android.os.*;
import android.view.Surface;
import android.util.Log;
import java.util.ArrayDeque;

// Preview has its own decoder so that the camera only needs a single output.
// Never hold up the outgoing stream for the display.
final class Monitor {
    private final HandlerThread thread=new HandlerThread("AirLens monitor");
    private final Handler h;
    private MediaCodec decoder;
    private final ArrayDeque<Integer> inputs=new ArrayDeque<>();
    private boolean keyNeeded=true;
    volatile boolean closing,portrait;
    volatile int displayed;
    volatile double brightness=-1;
    private final java.util.concurrent.atomic.AtomicInteger pending=new java.util.concurrent.atomic.AtomicInteger();
    private boolean skipUntilKey;
    private void sample(MediaCodec c,int i){
        try(Image image=c.getOutputImage(i)){
            if(image==null)return;
            Image.Plane plane=image.getPlanes()[0];
            java.nio.ByteBuffer y=plane.getBuffer();
            int angle=portrait?90:0,w=image.getWidth(),h=image.getHeight();
            int sum=0,margin=1+(w-FullFrame.activeWidth(w,h,angle))*12/w;
            int top=1+(h-FullFrame.activeHeight(w,h,angle))*7/h;
            for(int row=top;row<14-top;row++)for(int col=margin;col<24-margin;col++){
                int pos=(row*image.getHeight()/14)*plane.getRowStride()+(col*image.getWidth()/24)*plane.getPixelStride();
                sum+=y.get(y.position()+pos)&255;
            }
            brightness=Math.max(0,(sum/((14.0-2*top)*(24-2*margin))-16)*255/219);
        }
    }
    Monitor(Surface screen,int w,int height){
        thread.start();h=new Handler(thread.getLooper());
        h.post(()->{
            try{
                decoder=MediaCodec.createDecoderByType("video/avc");
                decoder.setCallback(new MediaCodec.Callback(){
                    public void onInputBufferAvailable(MediaCodec c,int i){if(c==decoder)inputs.add(i);}
                    public void onOutputBufferAvailable(MediaCodec c,int i,MediaCodec.BufferInfo b){
                        if(c==decoder)try{if(screen==null&&displayed%10==0)sample(c,i);
                            c.releaseOutputBuffer(i,screen!=null);displayed++;}catch(RuntimeException e){fail(e);}
                    }
                    public void onError(MediaCodec c,MediaCodec.CodecException e){if(c==decoder)fail(e);}
                    public void onOutputFormatChanged(MediaCodec c,MediaFormat f){}
                },h);
                MediaFormat fmt=MediaFormat.createVideoFormat("video/avc",w,height);
                fmt.setInteger(MediaFormat.KEY_MAX_INPUT_SIZE,1024*1024);
                if(screen==null)fmt.setInteger(MediaFormat.KEY_COLOR_FORMAT,MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible);
                decoder.configure(fmt,screen,null,0);decoder.start();
            }catch(Exception e){fail(e);}
        });
    }
    void show(byte[] bytes,long pts,boolean key){
        if(closing)return;
        if(pending.get()>=3){skipUntilKey=true;return;}
        if(skipUntilKey&&!key)return;
        skipUntilKey=false;pending.incrementAndGet();
        h.post(()->{
            pending.decrementAndGet();
            if(decoder==null||closing)return;
            if(inputs.isEmpty()){keyNeeded=true;return;}
            if(!key&&keyNeeded)return;
            try{
                int i=inputs.remove();
                decoder.getInputBuffer(i).put(bytes);
                decoder.queueInputBuffer(i,0,bytes.length,pts,key?1:0);
                keyNeeded=false;
            }catch(Exception e){fail(e);}
        });
    }
    private void fail(Exception e){Log.w("AirLens","Monitor stopped",e);close();}
    void close(){
        if(closing)return;
        closing=true;
        h.post(()->{
            if(decoder!=null){MediaCodec c=decoder;decoder=null;c.release();}
            thread.quitSafely();
        });
    }
}
