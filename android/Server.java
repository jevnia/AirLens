package com.local.airlens;

import java.net.*;
import java.io.*;
import java.util.*;
import java.util.concurrent.*;
import java.nio.charset.StandardCharsets;
import android.os.SystemClock;

final class Server {
    final MainActivity app;
    final Authority auth;
    final ExecutorService pool=Executors.newFixedThreadPool(9);
    final Set<Socket> clients=ConcurrentHashMap.newKeySet();
    final Discovery discovery;
    volatile Feed active;
    volatile boolean done;
    final ScheduledExecutorService expiry=Executors.newSingleThreadScheduledExecutor();
    Server(MainActivity a,InetAddress local)throws Exception{
        app=a;auth=new Authority(a,local);
        discovery=new Discovery(app,local);
        expiry.scheduleAtFixedRate(auth::expire,1,1,TimeUnit.SECONDS);
        pool.execute(()->{
            while(!done)try{
                Socket s=auth.listener.accept();
                if(done||!s.getInetAddress().isSiteLocalAddress()||clients.size()>=8){s.close();continue;}
                s.setSoTimeout(3000);s.setTcpNoDelay(true);clients.add(s);
                pool.execute(()->{
                    try{
                        serve(s);
                    }catch(Exception ignored){}
                    finally{clients.remove(s);close(s);}
                });
            }catch(Exception e){if(!done)android.util.Log.w("AirLens","accept",e);}
        });
    }
    static void close(Closeable c){try{c.close();}catch(Exception ignored){}}
    synchronized void close(){done=true;discovery.close();expiry.shutdownNow();auth.close();for(Socket s:clients)close(s);pool.shutdownNow();}
    String line(InputStream in)throws IOException{
        StringBuilder b=new StringBuilder();
        while(b.length()<2048){
            int c=in.read();if(c<0)throw new EOFException();if(c==10)return b.toString();
            if(c!=13)b.append((char)c);
        }
        throw new IOException();
    }
    // SO_TIMEOUT only bounds reads. A stalled TCP writer must not keep the camera awake.
    void watchWriter(Feed f){
        app.io.postDelayed(()->{
            if(done||active!=f||f.client.isClosed())return;
            if(SystemClock.elapsedRealtime()-f.progress>8000)f.close();else watchWriter(f);
        },2000);
    }
    void serve(Socket s)throws Exception{
        InputStream in=new BufferedInputStream(s.getInputStream());
        String[] req=line(in).split(" ");
        if(req.length<3||!req[0].equals("POST"))return;
        boolean valid=false;String proof="";
        for(int i=0;i<48;i++){
            String h=line(in).toLowerCase(Locale.ROOT);
            if(h.isEmpty()){if(!valid)return;break;}
            if(h.startsWith("origin:")||i==47)return;
            if(h.equals("x-airlens: 3"))valid=true;
            if(h.startsWith("x-airlens-proof: "))proof=h.substring(17);
        }
        String path=req[1];
        DataOutputStream out=new DataOutputStream(new BufferedOutputStream(s.getOutputStream(),path.startsWith("/live/")?196608:1024));
        String head="HTTP/1.1 200 OK\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Type: application/octet-stream\r\n";
        String ip=s.getInetAddress().getHostAddress();
        if(path.equals("/identity")){reply(out,head,discovery.identity());return;}
        if(path.equals("/nonce")){reply(out,head,auth.issue(ip));return;}
        String key=auth.verify(ip,path,proof);
        if("revoked".equals(key)){out.writeBytes("HTTP/1.1 410 Gone\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");out.flush();return;}
        if(key==null){out.writeBytes("HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");out.flush();return;}
        if(path.equals("/forget")){auth.forget(key.substring(0,128));reply(out,head,"ok");return;}
        if(path.startsWith("/join/")||path.startsWith("/pair/")||path.equals("/heartbeat")){reply(out,head,"ok");return;}
        if(!path.matches("/live/(1280/720|1440/1080|1920/1080|3840/2160|1080/1440|1080/1920|720/1280|2160/2880)/(15|24|30)(/(trace|quality|balanced|fast))?")){
            reply(out,head,control(path,key));return;
        }
        stream(s,path,key,out,head,in);
    }
    void reply(DataOutputStream out,String head,String result)throws IOException{
        byte[] data=result.getBytes(StandardCharsets.UTF_8);
        out.writeBytes(head+"Content-Length: "+data.length+"\r\n\r\n");out.write(data);out.flush();
    }
    String control(String path,String key)throws Exception{
        return path.equals("/clock")?Long.toString(System.nanoTime()/1000):app.control(path,auth,key);
    }
    void stream(Socket s,String path,String key,DataOutputStream out,String head,InputStream in)throws Exception{
        Feed f=new Feed(s,path);
        boolean fullHD=f.profileAvailable();
        s.setSendBufferSize(fullHD?65536:196608);
        android.net.wifi.WifiManager.WifiLock lock=null;
        android.os.PowerManager.WakeLock cpu=null;
        android.net.wifi.WifiManager.WifiLock wifi=null;
        int priority=android.os.Process.getThreadPriority(android.os.Process.myTid());
        synchronized(this){
            if(done)return;
            if(active!=null&&!active.client.isClosed()){
                out.writeBytes("HTTP/1.1 409 Busy\r\nContent-Length: 0\r\n\r\n");out.flush();return;
            }
            if(!auth.attach(key,s))return;
            active=f;watchWriter(f);
            app.streamStarted(this,f);
            app.io.post(()->{if(!done&&active==f)app.open(f);});
        }
        try{
            // Only an active stream needs CPU and Wi-Fi when the screen is off.
            try{
                cpu=app.getSystemService(android.os.PowerManager.class).newWakeLock(android.os.PowerManager.PARTIAL_WAKE_LOCK,"AirLens:live");
                cpu.acquire();
                wifi=app.getApplicationContext().getSystemService(android.net.wifi.WifiManager.class)
                    .createWifiLock(android.net.wifi.WifiManager.WIFI_MODE_FULL_HIGH_PERF,"AirLens:live");
                wifi.acquire();
            }catch(RuntimeException ignored){}
            if(fullHD){
                android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_DISPLAY);
                if(android.os.Build.VERSION.SDK_INT>=29)try{
                    android.net.wifi.WifiManager wm=app.getSystemService(android.net.wifi.WifiManager.class);
                    lock=wm.createWifiLock(android.net.wifi.WifiManager.WIFI_MODE_FULL_LOW_LATENCY,"AirLens");
                    lock.acquire();
                }catch(RuntimeException ignored){}
            }
            out.writeBytes(head+"\r\n");out.flush();
            long start=0;int count=0;
            while(!done&&active==f&&!s.isClosed()){
                Frame next=f.queue.poll(6,TimeUnit.SECONDS);if(next==null)break;
                {
                    out.writeInt(next.data.length);
                    out.writeInt((f.trace?4:0)|(next.key?1:0));
                    out.writeLong(next.pts);
                    if(f.trace){out.writeLong(next.ready);out.writeLong(System.nanoTime()/1000);}
                    out.write(next.data);out.flush();
                }
                long now=SystemClock.elapsedRealtime();
                f.progress=now;f.total++;f.bytes+=next.data.length;
                if(start==0)start=now;
                else if(++count>=f.fps){
                    f.kbps=f.bytes*8/Math.max(1,now-start);f.bytes=0;
                    f.rate=String.format(Locale.ROOT,"%.1f fps",1000.0*count/Math.max(1,now-start));
                    start=now;count=0;app.refresh();
                }
            }
        }finally{
            auth.detach(key,s);
            if(cpu!=null&&cpu.isHeld())cpu.release();
            if(wifi!=null&&wifi.isHeld())wifi.release();
            if(lock!=null&&lock.isHeld())lock.release();
            if(fullHD)android.os.Process.setThreadPriority(priority);
            synchronized(this){
                if(active==f){
                    active=null;
                    app.streamEnded(this);
                    app.io.post(()->{if(!done&&app.feed==f)app.open(null);});
                }
            }
        }
    }
    static class Frame{
        final byte[] data;final boolean key;final long pts,ready=System.nanoTime()/1000;
        Frame(byte[] d,long t,boolean k){data=d;pts=t;key=k;}
    }
    static class Feed{
        final Socket client;
        final int w,h,fps;
        final boolean trace;
        String test;
        long bytes;volatile long kbps;
        volatile int mode;
        boolean fallback;
        volatile Monitor monitor;
        int shortSide(){return Math.min(w,h);}
        boolean profileAvailable(){return shortSide()==1080&&fps==30;}
        boolean fast(){return profileAvailable()&&!fallback;}
        final ArrayBlockingQueue<Frame> queue=new ArrayBlockingQueue<>(2);
        volatile String capture="",encoder="",rate="连接中…";
        volatile int total,dropped;
        volatile long progress=SystemClock.elapsedRealtime();
        boolean waitKey=true;
        Feed(Socket s,String path){
            String[] parts=path.split("/");
            w=Integer.parseInt(parts[2]);h=Integer.parseInt(parts[3]);fps=Integer.parseInt(parts[4]);client=s;
            test=parts.length>5?parts[5]:"";trace=!test.isEmpty();
        }
        String title(){return w+" × "+h+"  /  "+fps;}
        String summary(){return title()+" "+encoder+" sent="+total+" skip="+dropped+" "+rate+" mode="+mode+" local="+(monitor==null?0:monitor.displayed)+" capture="+capture+" kbps="+kbps+" transport=airlens";}
        void close(){Server.close(client);}
        boolean send(byte[] data,long pts,boolean key){
            Frame oldest=queue.peek();
            boolean full=queue.remainingCapacity()==0||
                (oldest!=null&&System.nanoTime()/1000-oldest.ready>50000);
            if(full){dropped+=queue.size();queue.clear();waitKey=true;}
            if(key)waitKey=false;
            if(waitKey){dropped++;return full;}
            queue.offer(new Frame(data,pts,key));
            return false;
        }
    }
}
