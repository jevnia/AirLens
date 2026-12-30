package com.local.airlens;

import android.app.*;
import android.os.*;
import android.view.*;
import android.graphics.*;
import android.widget.*;
import android.content.pm.PackageManager;
import android.Manifest;
import android.util.*;
import android.hardware.camera2.*;
import android.media.*;
import java.net.*;
import java.util.*;
import java.util.concurrent.*;
import java.io.*;

public class MainActivity extends Activity implements TextureView.SurfaceTextureListener {
    TextureView preview;
    TextView status,info,badge;
    Button lens,focus,speed,sleep,rotate;
    LinearLayout root;
    ScrollView controls;
    OrientationEventListener orientation;
    volatile int rotationMode;
    int deviceAngle=-1;
    static final String SHARED_ANGLE="sharedAngle";
    volatile boolean background;
    Monitor monitor;
    volatile int preference;
    double gain=8.2;
    String host="",message="";
    volatile boolean running,front;
    volatile int ev=0,angle;
    FullFrame bridge;
    volatile float encodedPreviewRatio;
    HandlerThread thread;
    Handler io;
    final LensControls settings=new LensControls(this);
    volatile Server server;
    CameraDevice cam;
    CameraCaptureSession session;
    CaptureRequest.Builder req;
    CameraCharacteristics caps;
    Surface view,input;
    MediaCodec codec;
    int epoch;
    volatile Server.Feed feed;
    int dp(int n){return Math.round(n*getResources().getDisplayMetrics().density);}
    android.graphics.drawable.GradientDrawable shape(int color,int radius){
        android.graphics.drawable.GradientDrawable d=new android.graphics.drawable.GradientDrawable();
        d.setCornerRadius(dp(radius));d.setColor(color);return d;
    }
    TextView label(LinearLayout box,String title,int size,int color){
        TextView t=new TextView(this);t.setTextSize(size);t.setTextColor(color);t.setText(title);
        t.setIncludeFontPadding(false);t.setPadding(dp(4),dp(3),dp(4),dp(3));box.addView(t);return t;
    }
    LinearLayout row(LinearLayout box){
        LinearLayout r=new LinearLayout(this);r.setGravity(Gravity.CENTER_VERTICAL);
        box.addView(r,new LinearLayout.LayoutParams(-1,-2));return r;
    }
    Button button(LinearLayout row,String title,View.OnClickListener action){
        Button b=new Button(this);b.setText(title);b.setAllCaps(false);b.setTextSize(14);
        b.setTransformationMethod(null);b.setPadding(dp(5),dp(4),dp(5),dp(4));
        b.setMinHeight(dp(48));b.setMinWidth(0);b.setMinimumWidth(0);
        b.setTextColor(new android.content.res.ColorStateList(new int[][]{{-android.R.attr.state_enabled},{}},new int[]{0xff7b8f9e,0xffedf5fb}));
        b.setBackground(new android.graphics.drawable.RippleDrawable(android.content.res.ColorStateList.valueOf(0x405ce2cc),shape(0xff223341,12),null));
        b.setStateListAnimator(null);b.setOnClickListener(action);
        LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(0,-2,1);p.setMargins(dp(3),dp(3),dp(3),dp(3));
        row.addView(b,p);return b;
    }
    @Override public void onCreate(Bundle state){
        super.onCreate(state);
        if(Build.VERSION.SDK_INT>=33){
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT,this::leaveCameraScreen);
        }
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON|WindowManager.LayoutParams.FLAG_FULLSCREEN);
        preference=getPreferences(0).getInt("latency",2);
        root=new LinearLayout(this);root.setBackgroundColor(0xff060a0f);
        preview=new TextureView(this);preview.setSurfaceTextureListener(this);
        rotationMode=getPreferences(0).getInt(SHARED_ANGLE,0);
        angle=Math.max(0,rotationMode);
        orientation=new OrientationEventListener(this){
            int last=-1;
            public void onOrientationChanged(int raw){
                if(rotationMode>=0)return;
                int next=FullFrame.quadrant(last,raw);
                if(next==last)return;
                last=next;
                io.post(()->{deviceAngle=next;if(rotationMode<0)updateDirection();});
            }
        };
        root.addView(preview,new LinearLayout.LayoutParams(0,-1,1));
        controls=new ScrollView(this);root.addView(controls);arrange(getResources().getConfiguration());
        LinearLayout box=new LinearLayout(this);box.setOrientation(LinearLayout.VERTICAL);
        controls.setBackgroundColor(0xff101a25);controls.setFillViewport(true);
        box.setPadding(dp(12),dp(10),dp(12),dp(10));controls.addView(box);
        LinearLayout header=row(box);
        ImageView logo=new ImageView(this);logo.setImageResource(getApplicationInfo().icon);
        header.addView(logo,dp(32),dp(32));
        TextView brand=label(header,"AirLens",20,0xfff7fbff);brand.setTypeface(Typeface.DEFAULT_BOLD);
        brand.setLayoutParams(new LinearLayout.LayoutParams(0,-2,1));
        badge=label(header,"启动中",12,0xff70e1cc);
        badge.setPadding(dp(10),dp(5),dp(10),dp(5));badge.setBackground(shape(0xff153b3e,16));
        status=label(box,"正在启动…",14,0xffe8f1fa);
        info=label(box,"",12,0xffa0b7c8);info.setTextIsSelectable(true);
        LinearLayout first=row(box),second=row(box),third=row(box);
        lens=button(first,"切换镜头",v->io.post(()->change(!front)));
        rotate=button(first,"画面方向",v->chooseDirection());
        focus=button(second,"自动对焦",v->io.post(()->{settings.focusMM=0;apply(true);}));
        button(second,"曝光补偿",v->slider());
        speed=button(third,"画质模式",v->chooseMode());
        button(third,"授权设备",v->{if(server!=null)server.auth.manage();});
        sleep=button(row(box),"后台推流 · 按需开启",v->{
            if(!background){toggleBackground();return;}
            new AlertDialog.Builder(this).setTitle("关闭后台推流？")
                .setMessage("关闭后，离开 AirLens 或锁屏将中断电脑画面。")
                .setNegativeButton("保持开启",null).setPositiveButton("关闭", (d,i)->disableBackground()).show();
        });
        sleep.setTextColor(0xff72efda);
        sleep.setBackground(new android.graphics.drawable.RippleDrawable(android.content.res.ColorStateList.valueOf(0x405ce2cc),shape(0xff16413e,12),null));
        label(box,"连接后可返回桌面或锁屏，通知中可停止。",12,0xff95adbd);
        setContentView(root);
        thread=new HandlerThread("AirLens",android.os.Process.THREAD_PRIORITY_DISPLAY);thread.start();io=new Handler(thread.getLooper());
        getSystemService(android.net.ConnectivityManager.class).registerNetworkCallback(
            new android.net.NetworkRequest.Builder().addTransportType(android.net.NetworkCapabilities.TRANSPORT_WIFI).build(),network);
        if(!permitted())requestPermissions(new String[]{Manifest.permission.CAMERA},1);
    }
    static final String[] modes={"画质优先","均衡","极速"};
    void chooseMode(){
        new AlertDialog.Builder(this).setTitle("1080p · 30 fps").setSingleChoiceItems(
            new String[]{"画质优先   6.5 Mbps","均衡   低延迟、系统自动曝光","极速   短曝光、暗处噪点较多"},preference,(dialog,index)->{
                dialog.dismiss();preference=index;getPreferences(0).edit().putInt("latency",index).apply();
                io.post(()->{
                    Server.Feed f=feed;
                    if(f!=null&&f.profileAvailable()){f.fallback=false;open(f);}
                    refresh();
                });
            }).show();
    }
    boolean shortExposureAvailable(){
        if(front||android.os.Build.VERSION.SDK_INT<28)return false;
        Range<Integer> iso=caps.get(CameraCharacteristics.SENSOR_INFO_SENSITIVITY_RANGE);
        Range<Long> exp=caps.get(CameraCharacteristics.SENSOR_INFO_EXPOSURE_TIME_RANGE);
        Integer points=caps.get(CameraCharacteristics.TONEMAP_MAX_CURVE_POINTS);
        boolean manual=false,curve=false;
        for(int v:caps.get(CameraCharacteristics.REQUEST_AVAILABLE_CAPABILITIES))if(v==1)manual=true;
        for(int v:caps.get(CameraCharacteristics.TONEMAP_AVAILABLE_TONE_MAP_MODES))if(v==0)curve=true;
        return manual&&curve&&points!=null&&points>=64&&iso!=null&&exp!=null&&exp.contains(10000000L);
    }
    // Cap shutter time at 10 ms. Prefer sensor gain first, lift shadows only at the limit.
    void shortExposure(){
        Range<Integer> iso=caps.get(CameraCharacteristics.SENSOR_INFO_SENSITIVITY_RANGE);
        Range<Long> exp=caps.get(CameraCharacteristics.SENSOR_INFO_EXPOSURE_TIME_RANGE);
        double sensitivity=100*Math.pow(2,Math.min(gain,5));
        int chosen=iso.clamp((int)Math.round(sensitivity));
        long shutter=exp.clamp((long)(10000000*Math.min(1,sensitivity/chosen)));
        req.set(CaptureRequest.CONTROL_AE_MODE,CaptureRequest.CONTROL_AE_MODE_OFF);
        req.set(CaptureRequest.SENSOR_SENSITIVITY,chosen);
        req.set(CaptureRequest.SENSOR_EXPOSURE_TIME,shutter);
        req.set(CaptureRequest.SENSOR_FRAME_DURATION,33333333L);
        Range<Integer> boost=caps.get(CameraCharacteristics.CONTROL_POST_RAW_SENSITIVITY_BOOST_RANGE);
        if(boost!=null)req.set(CaptureRequest.CONTROL_POST_RAW_SENSITIVITY_BOOST,boost.clamp(230));
        double gamma=2.2+Math.max(0,gain-5)*0.93;
        float[] curve=new float[128];
        for(int i=0;i<64;i++){
            float v=i/63f;v*=v;
            curve[2*i]=v;curve[2*i+1]=(float)Math.pow(v,1.0/gamma);
        }
        req.set(CaptureRequest.TONEMAP_MODE,CaptureRequest.TONEMAP_MODE_CONTRAST_CURVE);
        req.set(CaptureRequest.TONEMAP_CURVE,new android.hardware.camera2.params.TonemapCurve(curve,curve,curve));
    }
    // The headless decoder samples luma at low frequency when no preview exists.
    void meter(int gen,double avg){
        if(epoch!=gen||session==null||settings.shutter!=0||avg<0)return;
        double target=82*Math.pow(2,ev/12.0);
        double diff=Math.log(target/Math.max(2,avg))/Math.log(2);
        if(Math.abs(diff)<0.16)return;
        double next=Math.max(-6,Math.min(8.35,gain+Math.max(-2.5,Math.min(1.5,diff*1.25))));
        if(Math.abs(next-gain)>0.06){gain=next;apply(false);}
    }
    void watchPreview(int gen,Server.Feed f,int previous){
        final Monitor watching=monitor;
        io.postDelayed(()->{
            if(epoch!=gen||watching==null||watching!=monitor)return;
            int shown=monitor.displayed;
            if(monitor.closing||(shown==previous&&previous==0)){
                f.fallback=true;open(f);return;
            }
            if(f.mode==2&&shown!=previous){
                if(view==null)meter(gen,watching.brightness);
                else runOnUiThread(()->{
                    if(!visible()||feed!=f)return;
                    Bitmap tiny=preview.getBitmap(24,14);
                    if(tiny==null)return;
                    long sum=0;
                    int margin=FullFrame.portrait(angle)?8:5;
                    for(int y=1;y<13;y++)for(int x=margin;x<24-margin;x++){
                        int p=tiny.getPixel(x,y);
                        sum+=54*Color.red(p)+183*Color.green(p)+19*Color.blue(p);
                    }
                    tiny.recycle();
                    final double avg=sum/(256.0*12*(24-2*margin));
                    io.post(()->{if(watching==monitor)meter(gen,avg);});
                });
            }
            watchPreview(gen,f,shown);
        },previous==0?1500:f.mode==2?350:1200);
    }
    void slider(){
        SeekBar b=new SeekBar(this);b.setMax(24);b.setProgress(ev+12);
        b.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener(){
            public void onStartTrackingTouch(SeekBar b){}
            public void onStopTrackingTouch(SeekBar b){}
            public void onProgressChanged(SeekBar b,int n,boolean touch){
                if(touch)io.post(()->{ev=n-12;apply(false);});
            }
        });
        new AlertDialog.Builder(this).setTitle("曝光补偿").setView(b).setPositiveButton("完成",null).show();
    }
    boolean permitted(){return checkSelfPermission(Manifest.permission.CAMERA)==PackageManager.PERMISSION_GRANTED;}
    private final android.net.ConnectivityManager.NetworkCallback network=new android.net.ConnectivityManager.NetworkCallback(){
        public void onLinkPropertiesChanged(android.net.Network n,android.net.LinkProperties lp){checkWifi();}
        public void onLost(android.net.Network n){checkWifi();}
    };
    private final Handler main=new Handler(Looper.getMainLooper());
    private final Runnable rebind=()->{
        if(!running&&!background)return;
        InetAddress local=wifiAddress();
        if(server!=null&&(local==null||!host.equals(local.getHostAddress())))stop();
        start();
    };
    void checkWifi(){main.removeCallbacks(rebind);main.postDelayed(rebind,500);}
    InetAddress wifiAddress(){
        try{
            NetworkInterface wifi=NetworkInterface.getByName("wlan0");
            if(wifi!=null)for(InetAddress a:Collections.list(wifi.getInetAddresses()))if(a instanceof Inet4Address)return a;
        }catch(SocketException ignored){}
        return null;
    }
    private static final int REQUEST_POWER=3;
    private boolean powerPending,restricted;
    boolean powerAllowed(){
        return getSystemService(PowerManager.class).isIgnoringBatteryOptimizations(getPackageName());
    }
    // Only called after the user starts screen-off streaming and the service is foreground.
    void requestStreamPower(){
        if(!running||!background||powerPending)return;
        restricted=!powerAllowed();refresh();
        if(!restricted)return;
        android.content.Intent request=new android.content.Intent(
            android.provider.Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS,
            android.net.Uri.fromParts("package",getPackageName(),null));
        try{
            powerPending=true;
            startActivityForResult(request,REQUEST_POWER);
        }catch(android.content.ActivityNotFoundException|SecurityException e){
            powerPending=false;
            Toast.makeText(this,"系统未提供单应用授权，锁屏后推流可能中断",Toast.LENGTH_LONG).show();
        }
    }
    @Override protected void onActivityResult(int code,int result,android.content.Intent data){
        super.onActivityResult(code,result,data);
        if(code!=REQUEST_POWER)return;
        powerPending=false;
        // Some ROMs return RESULT_CANCELED even when granted. Check the real policy.
        main.postDelayed(()->{
            if(!background||isDestroyed())return;
            restricted=!powerAllowed();refresh();
            if(restricted)Toast.makeText(this,"省电限制可能导致断流。重新开启息屏推流可再次申请。",Toast.LENGTH_LONG).show();
        },500);
    }
    // Only an authorized stream triggers automatic standby. Keep it alive
    // briefly on disconnect so the client can reconnect with the screen off.
    private boolean automaticService,autoSuppressed,permissionAuto;
    private final Runnable idleStop=()->{
        if(automaticService&&(server==null||server.active==null))endBackground();
    };
    void streamStarted(Server owner,Server.Feed client){
        main.post(()->{
            if(server!=owner||owner.active!=client||isDestroyed())return;
            main.removeCallbacks(idleStop);
            if(running&&!background&&!autoSuppressed)beginBackground(true);
        });
    }
    void streamEnded(Server owner){
        main.post(()->{
            if(server!=owner||owner.active!=null||!automaticService)return;
            main.removeCallbacks(idleStop);
            main.postDelayed(idleStop,90000);
        });
    }
    void toggleBackground(){
        if(background){disableBackground();return;}
        autoSuppressed=false;
        beginBackground(false);
    }
    void disableBackground(){autoSuppressed=true;endBackground();}
    void beginBackground(boolean automatic){
        if(background||isDestroyed())return;
        if(!running||!permitted()||server==null){
            Toast.makeText(this,"请先连接 Wi-Fi 并允许使用相机",Toast.LENGTH_SHORT).show();return;
        }
        if(Build.VERSION.SDK_INT>=33&&checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED){
            permissionAuto=automatic;
            requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},2);return;
        }
        automaticService=automatic;
        background=true;StreamService.owner=new java.lang.ref.WeakReference<>(this);
        if(automatic&&(server==null||server.active==null))main.postDelayed(idleStop,90000);
        try{
            startForegroundService(new android.content.Intent(this,StreamService.class));
            getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            refresh();
        }catch(RuntimeException e){endBackground();Toast.makeText(this,"请在前台开启息屏推流",Toast.LENGTH_SHORT).show();}
    }
    void endBackground(){
        main.removeCallbacks(idleStop);
        automaticService=false;
        if(!background)return;
        background=false;listen();StreamService.owner.clear();
        stopService(new android.content.Intent(this,StreamService.class));
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if(!running)stop();
        refresh();
    }
    @Override public void onRequestPermissionsResult(int r,String[] p,int[] g){
        super.onRequestPermissionsResult(r,p,g);
        if(r==2){
            if(g.length>0&&g[0]==PackageManager.PERMISSION_GRANTED){
                if(running)beginBackground(permissionAuto);else allowPending=true;
            }
            else {autoSuppressed=true;Toast.makeText(this,"开启通知后才能使用息屏推流",Toast.LENGTH_LONG).show();}
        }else start();
    }
    @Override protected void onResume(){
        super.onResume();running=true;listen();start();
        if(background){restricted=!powerAllowed();refresh();}
        if(allowPending){allowPending=false;beginBackground(permissionAuto);}
        if(server!=null&&server.active!=null)streamStarted(server,server.active);
    }
    private boolean allowPending;
    // A back gesture is navigation, not a request to tear down a live camera.
    // Leave the task and its service intact. Removing the task still stops it.
    private void leaveCameraScreen(){
        Server owner=server;
        if(!background&&owner!=null&&owner.active!=null&&!autoSuppressed)beginBackground(true);
        if(background){
            if(!moveTaskToBack(true))Toast.makeText(this,"请按主页键收起摄像头",Toast.LENGTH_SHORT).show();
            return;
        }
        finish();
    }
    @SuppressWarnings("deprecation")
    @Override public void onBackPressed(){leaveCameraScreen();}
    @Override public void onConfigurationChanged(android.content.res.Configuration config){
        super.onConfigurationChanged(config);
        arrange(config);
        preview.post(()->{if(visible()&&preview.getWidth()>0&&preview.getHeight()>0)fit();});
    }
    @Override protected void onPause(){running=false;listen();hidePreview();super.onPause();}
    @Override protected void onDestroy(){
        running=false;orientation.disable();endBackground();stop();
        getSystemService(android.net.ConnectivityManager.class).unregisterNetworkCallback(network);
        main.removeCallbacksAndMessages(null);
        io.post(()->thread.quitSafely());super.onDestroy();
    }
    public void onSurfaceTextureAvailable(SurfaceTexture s,int w,int h){fit();start();}
    public boolean onSurfaceTextureDestroyed(SurfaceTexture s){hidePreview();return true;}
    void hidePreview(){
        if(!background){stop();return;}
        io.post(()->{
            if(!background||visible()||view==null)return;
            if(feed==null||!feed.fast()){open(feed);return;}
            // A single-output camera never targets the preview. Leave encoder and TCP intact.
            detachMonitor();
            view.release();view=null;
            if(feed.mode==2)attachMonitor(feed);
        });
    }
    boolean visible(){return running&&preview.isAvailable();}
    boolean active(){return visible()||(background&&feed!=null);}
    void detachMonitor(){
        if(feed!=null)feed.monitor=null;
        if(monitor!=null){monitor.close();monitor=null;}
        if(encodedPreviewRatio!=0){encodedPreviewRatio=0;runOnUiThread(this::fit);}
    }
    void attachMonitor(Server.Feed f){
        monitor=new Monitor(view,f.w,f.h);
        monitor.portrait=FullFrame.portrait(angle);
        encodedPreviewRatio=view==null?0:(float)f.w/f.h;
        runOnUiThread(this::fit);
        f.monitor=monitor;
        watchPreview(epoch,f,0);
        if(codec!=null){
            Bundle params=new Bundle();params.putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME,0);
            try{codec.setParameters(params);}catch(IllegalStateException ignored){}
        }
    }
    void showPreview(){
        if(!visible()||view!=null)return;
        if(feed==null||!feed.fast()||codec==null){open(feed);return;}
        detachMonitor();
        SurfaceTexture st=preview.getSurfaceTexture();if(st==null)return;
        st.setDefaultBufferSize(1280,960);view=new Surface(st);
        attachMonitor(feed);
    }
    // TextureView has already applied the producer's transform. Map its
    // normalized screen coordinates back to sensor axes before fitting. A
    // decoder surface and a camera surface can use different orientations.
    private final float[] textureMatrix=new float[16];
    private int xx=1,xy=0,yx=0,yy=1;
    private static int axis(float v){return v>.5f?1:v<-.5f?-1:0;}
    public void onSurfaceTextureUpdated(SurfaceTexture s){
        s.getTransformMatrix(textureMatrix);
        int a=axis(textureMatrix[0]), b=axis(-textureMatrix[4]);
        int c=axis(textureMatrix[1]), d=axis(-textureMatrix[5]);
        if(Math.abs(a*d-b*c)!=1||(a==xx&&b==xy&&c==yx&&d==yy))return;
        xx=a;xy=b;yx=c;yy=d;
        fit();
    }
    public void onSurfaceTextureSizeChanged(SurfaceTexture s,int w,int h){fit();}
    void arrange(android.content.res.Configuration config){
        boolean vertical=config.orientation==android.content.res.Configuration.ORIENTATION_PORTRAIT;
        root.setOrientation(vertical?LinearLayout.VERTICAL:LinearLayout.HORIZONTAL);
        preview.setLayoutParams(vertical?new LinearLayout.LayoutParams(-1,0,1):new LinearLayout.LayoutParams(0,-1,1));
        controls.setLayoutParams(vertical?new LinearLayout.LayoutParams(-1,dp(Math.min(334,config.screenHeightDp*43/100))):new LinearLayout.LayoutParams(dp(Math.min(286,config.screenWidthDp*40/100)),-1));
    }
    void chooseDirection(){
        new AlertDialog.Builder(this).setTitle("画面方向").setSingleChoiceItems(
            new String[]{"自动跟随","0° · 原方向","90° · 向右","180° · 倒转","270° · 向左"},
            rotationMode<0?0:1+rotationMode/90,(dialog,index)->{
                dialog.dismiss();
                io.post(()->setDirection((index-1)*90));
            }).show();
    }
    void listen(){
        if(rotationMode<0&&(running||background)&&orientation.canDetectOrientation())orientation.enable();
        else orientation.disable();
    }
    // Mode, lens changes and frame production are serialized on the camera handler.
    void setDirection(int value){
        rotationMode=value<0?-1:value;
        getPreferences(0).edit().putInt(SHARED_ANGLE,rotationMode).apply();
        updateDirection();
        main.post(this::listen);
    }
    void updateDirection(){
        Integer sensor=caps==null?null:caps.get(CameraCharacteristics.SENSOR_ORIENTATION);
        int next=rotationMode>=0?rotationMode:
            sensor==null||deviceAngle<0?angle:FullFrame.follow(sensor,front,deviceAngle);
        angle=next;
        if(bridge!=null)bridge.setAngle(next);
        if(monitor!=null)monitor.portrait=FullFrame.portrait(next);
        main.post(this::fit);
        refresh();
    }
    String direction(){return (rotationMode<0?"auto":Integer.toString(rotationMode))+" "+angle;}
    void fit(){
        int w=preview.getWidth(),h=preview.getHeight();
        if(w<=0||h<=0)return;
        int degrees=angle;
        float aspect=FullFrame.portrait(degrees)?.75f:4f/3;
        float outH=Math.min(h,w/aspect),outW=outH*aspect;
        float encoded=encodedPreviewRatio;
        int a=xx,b=xy,c=yx,d=yy;
        if(encoded>0){
            // The encoder already rotated the pixels. Remove only its padding.
            if(encoded>aspect)outW*=encoded/aspect;
            else outH*=aspect/encoded;
        }else{
            // A separate camera preview needs the same clockwise turn as GL.
            for(int n=0;n<degrees;n+=90){
                int x=a,y=b;a=-c;b=-d;c=x;d=y;
            }
        }
        Matrix m=new Matrix();
        m.setValues(new float[]{
            a*outW/w,b*outW/h,(w-(a+b)*outW)*.5f,
            c*outH/w,d*outH/h,(h-(c+d)*outH)*.5f,
            0f,0f,1f});
        preview.setTransform(m);
    }
    void start(){
        if(!visible()&&!background)return;
        if(server!=null){io.post(this::showPreview);return;}
        if(!permitted()){status.setText("需要允许使用相机");return;}
        try{
            InetAddress address=wifiAddress();
            if(address==null)throw new IOException("请连接 Wi-Fi");
            host=address.getHostAddress();
            server=new Server(this,address);
            io.post(()->open(null));
        }catch(Exception e){status.setText(e.getMessage());}
    }
    void stop(){
        if(server!=null){server.close();server=null;}
        io.post(()->{feed=null;release();});
    }
    void refresh(){runOnUiThread(()->{
        Server.Feed f=feed;
        badge.setText(message.length()>0?"连接中":f==null?"待机":"●  推流中");
        status.setText(message.length()>0?message:f==null?"等待已授权电脑连接":f.w+" × "+f.h+"    "+f.rate);
        info.setText(host+"   ·   "+(FullFrame.portrait(angle)?"3∶4":"4∶3")+"   ·   "+(caps==null?100:settings.percent())+"%   ·   "+angle+"°");

        sleep.setText(!background?(autoSuppressed?"后台推流 · 已关闭":"后台推流 · 按需开启"):
            restricted?"后台推流 · 省电受限":automaticService?"后台推流 · 自动运行":"后台推流 · 持续待机");
        speed.setText(modes[preference]);
        speed.setEnabled(f==null||f.profileAvailable());
        lens.setText(front?"切换至后置":"切换至前置");
        rotate.setText(rotationMode<0?"自动跟随":"方向 "+angle+"°");
    });}
    void release(){
        epoch++;
        detachMonitor();
        if(session!=null){session.close();session=null;}req=null;
        if(cam!=null){cam.close();cam=null;}
        if(bridge!=null){bridge.close();bridge=null;}
        if(codec!=null){try{codec.stop();}catch(Exception ignored){}codec.release();codec=null;}
        if(input!=null){input.release();input=null;}
        if(view!=null){view.release();view=null;}
    }
    void failure(int gen,Exception ex){
        if(epoch!=gen)return;
        Log.e("AirLens","Camera",ex);message="启动失败 · "+ex.getMessage();
        Server.Feed f=feed;
        if(f!=null&&f.fast()&&!f.fallback){
            f.fallback=true;open(f);return;
        }
        release();refresh();
        if(f!=null)f.close();
    }
    void change(boolean value){
        if(value==front)return;
        front=value;ev=0;settings.reset();
        open(feed);
    }
    void open(Server.Feed f){
        release();feed=f;
        if(!active()){message="";return;}
        final int gen=epoch;
        message="正在打开"+(front?"前置":"后置")+"镜头…";refresh();
        try{
            CameraManager mgr=getSystemService(CameraManager.class);
            String id=null;
            for(String key:mgr.getCameraIdList()){
                caps=mgr.getCameraCharacteristics(key);
                if(caps.get(CameraCharacteristics.LENS_FACING)==(front?0:1)){id=key;break;}
            }
            if(id==null)throw new IOException("找不到镜头");
            updateDirection();
            if(f!=null){
                f.mode=f.fast()?preference:0;
                if(f.test.equals("quality"))f.mode=0;
                if(f.fast()&&f.test.equals("balanced"))f.mode=1;
                if(f.fast()&&f.test.equals("fast"))f.mode=2;
                if(f.mode==2&&!shortExposureAvailable())f.mode=1;
                f.monitor=null;
            }
            if(visible()){
                SurfaceTexture st=preview.getSurfaceTexture();
                if(st!=null){st.setDefaultBufferSize(1280,960);view=new Surface(st);}
            }
            mgr.openCamera(id,new CameraDevice.StateCallback(){
                public void onDisconnected(CameraDevice d){d.close();failure(gen,new IOException("连接中断"));}
                public void onError(CameraDevice d,int err){d.close();failure(gen,new IOException("camera "+err));}
                public void onOpened(CameraDevice d){
                    if(gen!=epoch||!active()){d.close();return;}
                    cam=d;
                    try{
                        List<Surface> targets=new ArrayList<>();
                        req=d.createCaptureRequest(f==null?CameraDevice.TEMPLATE_PREVIEW:CameraDevice.TEMPLATE_RECORD);
                        if(f!=null&&f.fast()){
                            if(view!=null||f.mode==2)attachMonitor(f);
                        }
                        if(f!=null&&f.mode!=0){
                            req.set(CaptureRequest.NOISE_REDUCTION_MODE,0);
                            req.set(CaptureRequest.EDGE_MODE,0);
                            req.set(CaptureRequest.HOT_PIXEL_MODE,0);
                            req.set(CaptureRequest.COLOR_CORRECTION_ABERRATION_MODE,0);
                            req.set(CaptureRequest.STATISTICS_FACE_DETECT_MODE,0);
                        }
                        if(view!=null&&(f==null||!f.fast())){targets.add(view);req.addTarget(view);}
                        req.set(CaptureRequest.CONTROL_VIDEO_STABILIZATION_MODE,0);
                        if(f!=null){encoder(f,gen);targets.add(input);req.addTarget(input);}
                        d.createCaptureSession(targets,new CameraCaptureSession.StateCallback(){
                            public void onConfigureFailed(CameraCaptureSession s){failure(gen,new IOException("不支持此规格"));}
                            public void onConfigured(CameraCaptureSession s){
                                if(gen!=epoch||!active()){s.close();return;}
                                session=s;message="";apply(false);refresh();

                            }
                        },io);
                    }catch(Exception e){failure(gen,e);}
                }
            },io);
        }catch(Exception e){failure(gen,e);}
    }
    void apply(boolean trigger){
        if(session==null||req==null)return;
        try{
            ev=caps.get(CameraCharacteristics.CONTROL_AE_COMPENSATION_RANGE).clamp(ev);
            req.set(CaptureRequest.CONTROL_AE_EXPOSURE_COMPENSATION,ev);
            int fps=feed==null?30:feed.fps;
            Range<Integer> rate=new Range<>(30,30);
            for(Range<Integer> a:caps.get(CameraCharacteristics.CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES)){
                if(a.getLower()==fps&&a.getUpper()==fps)rate=a;
            }
            req.set(CaptureRequest.CONTROL_AE_TARGET_FPS_RANGE,rate);
            settings.apply(req,fps);
            boolean canFocus=false;
            for(int a:caps.get(CameraCharacteristics.CONTROL_AF_AVAILABLE_MODES))if(a==3)canFocus=true;
            final boolean af=canFocus;runOnUiThread(()->focus.setEnabled(af));
            if(af&&settings.focusMM==0){
                req.set(CaptureRequest.CONTROL_AF_MODE,3);
                if(trigger){
                    req.set(CaptureRequest.CONTROL_AF_TRIGGER,1);
                    session.capture(req.build(),null,io);
                    int gen=epoch;io.postDelayed(()->{
                        if(epoch==gen&&session!=null)try{
                            req.set(CaptureRequest.CONTROL_AF_TRIGGER,2);
                            session.capture(req.build(),null,io);req.set(CaptureRequest.CONTROL_AF_TRIGGER,0);
                        }catch(Exception ignored){}
                    },800);
                }
                req.set(CaptureRequest.CONTROL_AF_TRIGGER,0);
            }
            session.setRepeatingRequest(req.build(),settings,io);
        }catch(Exception e){failure(epoch,e);}
    }
    void encoder(Server.Feed f,int gen)throws IOException {
        MediaFormat fmt=MediaFormat.createVideoFormat("video/avc",f.w,f.h);
        fmt.setInteger(MediaFormat.KEY_COLOR_FORMAT,MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
        fmt.setInteger(MediaFormat.KEY_FRAME_RATE,f.fps);
        fmt.setFloat("max-fps-to-encoder",f.fps);
        if(f.fast()){
            fmt.setInteger(MediaFormat.KEY_PRIORITY,0);
            // Codec throughput hint, independent of the 30 fps sensor/output rate.
            fmt.setInteger(MediaFormat.KEY_OPERATING_RATE,240);
            fmt.setInteger(MediaFormat.KEY_LATENCY,0);
            fmt.setInteger(MediaFormat.KEY_BITRATE_MODE,MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR);
        }
        fmt.setInteger(MediaFormat.KEY_BIT_RATE,f.mode!=0?2800000:(f.shortSide()>=2160?15500000:f.shortSide()>=1080?6500000:3600000)*f.fps/30);
        fmt.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL,1);
        fmt.setInteger("max-bframes",0);
        codec=MediaCodec.createEncoderByType("video/avc");
        f.encoder=codec.getName();
        codec.setCallback(new MediaCodec.Callback(){
            byte[] header=new byte[0];
            public void onError(MediaCodec c,MediaCodec.CodecException e){failure(gen,e);}
            public void onInputBufferAvailable(MediaCodec c,int index){}
            public void onOutputFormatChanged(MediaCodec c,MediaFormat m){Log.i("AirLens",f.title()+" "+f.encoder);}
            public void onOutputBufferAvailable(MediaCodec c,int idx,MediaCodec.BufferInfo b){
                if(epoch!=gen||codec!=c)return;
                try{
                    boolean key=(b.flags&1)!=0,config=(b.flags&2)!=0;
                    int off=key&&!config?header.length:0;
                    byte[] frame=new byte[off+b.size];
                    if(off>0)System.arraycopy(header,0,frame,0,off);
                    c.getOutputBuffer(idx).get(frame,off,b.size);
                    if(config)header=frame;
                    else if(b.size>0&&f.send(frame,b.presentationTimeUs,key)){
                        Bundle params=new Bundle();
                        params.putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME,0);
                        try{c.setParameters(params);}catch(IllegalStateException ignored){}
                    }
                    if(!config&&monitor!=null&&b.size>0)monitor.show(frame,b.presentationTimeUs,key);
                }finally{c.releaseOutputBuffer(idx,false);}
            }
        },io);
        codec.configure(fmt,null,null,MediaCodec.CONFIGURE_FLAG_ENCODE);
        // Even 4:3 clients may rotate while streaming. Keep the session alive.
        Size[] sizes=caps.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP).getOutputSizes(SurfaceTexture.class);
        Size camera=FullFrame.cameraSize(sizes,f.shortSide());
        f.capture=camera.toString();
        bridge=new FullFrame();bridge.setAngle(angle);
        input=bridge.open(codec.createInputSurface(),camera,f.w,f.h,io,e->failure(gen,e));
        codec.start();
    }
    String control(String path,Authority auth,String key)throws Exception {
        FutureTask<String> task=new FutureTask<>(()->{
            if(!auth.valid(key))return "denied";
            if(path.equals("/lens/front")||path.equals("/lens/back"))change(path.endsWith("front"));
            if(path.startsWith("/lens"))return front?"front":"back";
            if(path.matches("/rotation/(auto|0|90|180|270)")){
                setDirection(path.endsWith("/auto")?-1:Integer.parseInt(path.substring(10)));
                return direction();
            }
            if(path.equals("/rotation"))return direction();
            if(path.equals("/param/roll")||path.startsWith("/param/roll/")){
                if(!path.equals("/param/roll")){
                    if(!path.matches("/param/roll/(-?180|-?90|0)/[12]"))return "invalid";
                    int value=Integer.parseInt(path.split("/")[3]);
                    setDirection(path.endsWith("/1")?-1:(value+360)%360);
                }
                return "-180 180 90 0 3 "+(angle>180?angle-360:angle)+" "+(rotationMode<0?1:2);
            }
            if(path.startsWith("/param/"))return settings.handle(path);
            if(path.matches("/mode/[012]")){
                preference=path.charAt(6)-'0';getPreferences(0).edit().putInt("latency",preference).apply();
                Server.Feed f=feed;if(f!=null&&f.profileAvailable()){f.test="";f.fallback=false;open(f);}
                refresh();return ""+preference;
            }
            if(path.equals("/mode"))return ""+(feed==null?preference:feed.mode);
            if(path.equals("/power"))return background?"on":"off";
            if(path.equals("/focus"))settings.focusMM=0;
            if(path.startsWith("/zoom/"))return "unsupported";
            else if(path.startsWith("/exposure/"))ev=Integer.parseInt(path.substring(10));
            else if(path.equals("/status"))return (feed==null?"idle":feed.summary())+" "+(front?"front":"back")+" direction="+(rotationMode<0?"auto":angle)+" angle="+angle+" "+message;
            else if(!path.equals("/settings")&&!path.equals("/focus"))return "invalid";
            if(!path.equals("/settings"))apply(path.equals("/focus"));
            return (caps==null?100:settings.percent())+" "+ev;
        });
        io.post(task);return task.get(4,TimeUnit.SECONDS);
    }
}
