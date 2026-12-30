package com.local.airlens;

import android.content.Context;
import android.net.wifi.WifiManager;
import java.net.*;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.UUID;
import java.util.regex.Pattern;

// Discovery conveys no authority. No periodic announcements or video over UDP.
final class Discovery implements java.io.Closeable {
    private static final Pattern QUERY=Pattern.compile("AIRLENS/1 [0-9a-f]{32}");
    private final String id;
    private final InetAddress local;
    private MulticastSocket socket;
    private WifiManager.MulticastLock multicast;
    Discovery(MainActivity app,InetAddress address){
        local=address;
        android.content.SharedPreferences prefs=app.getPreferences(0);
        id=prefs.getString("device",UUID.randomUUID().toString());
        if(!prefs.contains("device"))prefs.edit().putString("device",id).apply();
        try{
            socket=new MulticastSocket(18882);
            socket.setBroadcast(true);
            try{
                NetworkInterface wifi=NetworkInterface.getByInetAddress(local);
                socket.joinGroup(new InetSocketAddress("239.255.188.81",18882),wifi);
                multicast=app.getApplicationContext().getSystemService(WifiManager.class).createMulticastLock("AirLens:find");
                multicast.acquire();
            }catch(Exception ignored){} // broadcast and manual IP still work
            new Thread(this::listen,"AirLens discovery").start();
        }catch(IOException e){close();android.util.Log.w("AirLens","Manual address only",e);}
    }
    private volatile long selectedUntil;
    void select(){selectedUntil=android.os.SystemClock.elapsedRealtime()+60000;}
    private void listen(){
        byte[] buf=new byte[96];
        DatagramPacket p=new DatagramPacket(buf,buf.length);
        while(!socket.isClosed())try{
            p.setLength(buf.length);socket.receive(p);
            if(!p.getAddress().isSiteLocalAddress())continue;
            String query=new String(buf,0,p.getLength(),StandardCharsets.US_ASCII);
            if(!QUERY.matcher(query).matches())continue;
            byte[] answer=(query+" "+id+(android.os.SystemClock.elapsedRealtime()<selectedUntil?" 1":"")).getBytes(StandardCharsets.US_ASCII);
            socket.send(new DatagramPacket(answer,answer.length,p.getSocketAddress()));
        }catch(IOException e){if(!socket.isClosed())android.util.Log.w("AirLens","Discovery",e);}
    }
    public void close(){
        if(socket!=null)socket.close();
        if(multicast!=null&&multicast.isHeld())multicast.release();
    }
    String identity(){return id;}
}
