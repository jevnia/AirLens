package com.local.airlens;

import android.app.AlertDialog;
import android.content.SharedPreferences;
import android.os.SystemClock;
import android.security.keystore.*;
import java.io.*;
import java.math.BigInteger;
import java.net.*;
import java.security.*;
import java.security.spec.*;
import java.util.*;
import java.util.concurrent.*;
import javax.net.ssl.*;
import javax.security.auth.x500.X500Principal;
import static java.nio.charset.StandardCharsets.*;

final class Authority {
    private final SharedPreferences records,blocked;
    private final MainActivity app;
    private final SecureRandom random=new SecureRandom();
    private final Map<String,Long> challenges=new LinkedHashMap<>(),leases=new HashMap<>();
    private final Map<String,Socket> streams=new HashMap<>();
    private long nextPrompt;
    private boolean waiting,closed;
    private final String fingerprint;
    final SSLServerSocket listener;
    private static final String ALIAS="AirLens.Server.TLS3";

    Authority(MainActivity activity,InetAddress local)throws Exception{
        app=activity;
        blocked=app.getSharedPreferences("blocked",0);
        records=app.getSharedPreferences("approved",0);
        KeyStore store=KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        if(!store.containsAlias(ALIAS)){
            KeyPairGenerator g=KeyPairGenerator.getInstance("EC","AndroidKeyStore");
            g.initialize(new KeyGenParameterSpec.Builder(ALIAS,KeyProperties.PURPOSE_SIGN|KeyProperties.PURPOSE_VERIFY)
                .setAlgorithmParameterSpec(new ECGenParameterSpec("secp256r1"))
                .setCertificateSubject(new X500Principal("CN=AirLens"))
                .setCertificateNotBefore(new Date(1577836800000L))
                .setCertificateNotAfter(new Date(2524608000000L))
                // Conscrypt signs the already-hashed TLS handshake with NONEwithECDSA.
                .setDigests(KeyProperties.DIGEST_NONE,KeyProperties.DIGEST_SHA256,KeyProperties.DIGEST_SHA384,KeyProperties.DIGEST_SHA512).build());
            g.generateKeyPair();
        }
        fingerprint=hex(MessageDigest.getInstance("SHA-256").digest(store.getCertificate(ALIAS).getEncoded()));
        KeyManagerFactory keys=KeyManagerFactory.getInstance(KeyManagerFactory.getDefaultAlgorithm());
        keys.init(store,null);
        SSLContext tls=SSLContext.getInstance("TLS");
        X509KeyManager km=(X509KeyManager)keys.getKeyManagers()[0];
        X509KeyManager serverKey=new X509KeyManager(){
            public String chooseServerAlias(String type,Principal[] issuers,Socket socket){return "EC".equals(type)?ALIAS:null;}
            public String[] getServerAliases(String type,Principal[] issuers){return "EC".equals(type)?new String[]{ALIAS}:null;}
            public String chooseClientAlias(String[] types,Principal[] issuers,Socket socket){return null;}
            public String[] getClientAliases(String type,Principal[] issuers){return null;}
            public PrivateKey getPrivateKey(String alias){return km.getPrivateKey(ALIAS);}
            public java.security.cert.X509Certificate[] getCertificateChain(String alias){return km.getCertificateChain(ALIAS);}
        };
        tls.init(new KeyManager[]{serverKey},null,random);
        listener=(SSLServerSocket)tls.getServerSocketFactory().createServerSocket();
        listener.setEnabledProtocols(new String[]{"TLSv1.2"});
        listener.setReuseAddress(true);
        listener.bind(new InetSocketAddress(local,18881),12);
    }
    static String hex(byte[] bytes){
        StringBuilder s=new StringBuilder();
        for(byte b:bytes)s.append(Character.forDigit((b>>4)&15,16)).append(Character.forDigit(b&15,16));
        return s.toString();
    }
    static byte[] bytes(String s){
        if(!s.matches("(?:[a-f0-9]{2})+"))throw new IllegalArgumentException();
        byte[] b=new byte[s.length()/2];
        for(int i=0;i<b.length;i++)b[i]=(byte)Integer.parseInt(s.substring(i*2,i*2+2),16);
        return b;
    }
    synchronized String issue(String ip){
        long now=SystemClock.elapsedRealtime();
        challenges.values().removeIf(t->t<=now);
        if(closed||challenges.size()>=96)return "";
        byte[] b=new byte[32];random.nextBytes(b);
        String nonce=hex(b);
        challenges.put(ip+" "+nonce,now+10000);
        return nonce;
    }
    private synchronized boolean consume(String ip,String nonce){
        Long until=challenges.remove(ip+" "+nonce);
        return !closed&&until!=null&&until>SystemClock.elapsedRealtime();
    }
    // CNG uses fixed-width r || s. Android Signature accepts DER.
    static byte[] der(byte[] raw)throws IOException{
        ByteArrayOutputStream out=new ByteArrayOutputStream();
        out.write(48);out.write(0);
        for(int i=0;i<64;i+=32){
            byte[] value=new BigInteger(1,Arrays.copyOfRange(raw,i,i+32)).toByteArray();
            out.write(2);out.write(value.length);out.write(value);
        }
        byte[] result=out.toByteArray();result[1]=(byte)(result.length-2);return result;
    }
    String verify(String ip,String path,String header)throws Exception{
        String[] a=header.split(" ");
        if(a.length!=3||!a[0].matches("[a-f0-9]{128}")||a[1].length()!=64||a[2].length()!=128||!consume(ip,a[1]))return null;
        String pub=a[0];
        boolean pair=path.matches("/(?:pair|join)/(?:[0-9a-f]{2}){1,128}");
        if(!pair&&!records.contains(pub)&&!blocked.contains(pub))return null;
        byte[] encoded=bytes("3059301306072a8648ce3d020106082a8648ce3d03010703420004"+pub);
        Signature checker=Signature.getInstance("SHA256withECDSA");
        checker.initVerify(KeyFactory.getInstance("EC").generatePublic(new X509EncodedKeySpec(encoded)));
        checker.update(("AirLens3\n"+fingerprint+"\n"+a[1]+"\n"+path).getBytes(US_ASCII));
        if(!checker.verify(der(bytes(a[2]))))return null;
        if(blocked.contains(pub))return "revoked";
        if(pair&&!records.contains(pub)){
            String name=new String(bytes(path.substring(6)),UTF_8).replaceAll("[^\\p{L}\\p{N}_. -]","?");
            if(!approve(pub,name,ip))return null;
        }
        synchronized(this){
            if(closed||!records.contains(pub))return null;
            String key=pub+" "+ip;
            if(pair||path.equals("/heartbeat")||path.startsWith("/live/"))
                leases.put(key,SystemClock.elapsedRealtime()+60000);
            return key;
        }
    }

    private boolean approve(String pub,String name,String ip){
        synchronized(this){
            long now=SystemClock.elapsedRealtime();
            if(closed||waiting||now<nextPrompt||!app.visible()||records.getAll().size()>=32)return false;
            waiting=true;nextPrompt=now+65000;
        }
        // Return immediately. A subsequent signed request observes the decision.
        app.runOnUiThread(()->{
            synchronized(this){
                if(closed||!app.visible()){waiting=false;return;}
            }
            AlertDialog prompt=new AlertDialog.Builder(app).setTitle(app.tr(R.string.pair_title))
                .setMessage(app.tr(R.string.pair_text,name,ip,pub.substring(0,12)))
                .setPositiveButton(app.tr(R.string.allow),(d,w)->{
                    synchronized(this){
                        if(!closed&&app.visible()&&!blocked.contains(pub)&&records.edit().putString(pub,name+" · "+ip).commit())
                            nextPrompt=SystemClock.elapsedRealtime()+8000;
                    }
                })
                .setNegativeButton(app.tr(R.string.deny),(d,w)->{
                    if(blocked.getAll().size()<64)blocked.edit().putString(pub,name+" · "+ip).commit();
                }).setOnDismissListener(d->{synchronized(this){waiting=false;}}).show();
            app.getWindow().getDecorView().postDelayed(()->{if(prompt.isShowing())prompt.dismiss();},44000);
        });
        return false;
    }
    synchronized boolean valid(String key){
        return !closed&&key!=null&&records.contains(key.substring(0,128));
    }
    synchronized boolean attach(String key,Socket stream){
        if(!valid(key)||leases.getOrDefault(key,0L)<=SystemClock.elapsedRealtime())return false;
        streams.put(key,stream);return true;
    }
    synchronized void detach(String key,Socket stream){streams.remove(key,stream);}
    synchronized void expire(){
        long now=SystemClock.elapsedRealtime();
        leases.entrySet().removeIf(e->{
            if(e.getValue()>now)return false;
            Server.close(streams.remove(e.getKey()));return true;
        });
    }
    synchronized void close(){
        closed=true;challenges.clear();leases.clear();
        for(Socket s:streams.values())Server.close(s);
        streams.clear();Server.close(listener);
    }
    synchronized void revoke(String pub){
        blocked.edit().putString(pub,records.getString(pub,"")).commit();
        forget(pub);
    }
    synchronized void forget(String pub){
        records.edit().remove(pub).commit();
        leases.keySet().removeIf(k->k.startsWith(pub+" "));
        streams.entrySet().removeIf(e->{
            if(!e.getKey().startsWith(pub+" "))return false;
            Server.close(e.getValue());return true;
        });
    }
    void manage(){
        ArrayList<String> ids=new ArrayList<>(records.getAll().keySet());
        String[] labels=new String[ids.size()];
        for(int i=0;i<ids.size();i++){
            String key=ids.get(i);
            labels[i]=records.getString(key,"")+"\n"+key.substring(0,12);
        }
        AlertDialog.Builder b=new AlertDialog.Builder(app).setTitle(app.tr(R.string.authorized));
        b.setNeutralButton(app.tr(R.string.select_phone),(d,w)->{
            if(app.server!=null)app.server.discovery.select();
            synchronized(this){nextPrompt=0;}
            android.widget.Toast.makeText(app,app.tr(R.string.selected),android.widget.Toast.LENGTH_LONG).show();
        });
        if(!blocked.getAll().isEmpty())b.setPositiveButton(app.tr(R.string.blocked),(d,w)->{
            ArrayList<String> keys=new ArrayList<>(blocked.getAll().keySet());
            String[] list=new String[keys.size()];
            for(int i=0;i<list.length;i++)list[i]=blocked.getString(keys.get(i),"")+" · "+keys.get(i).substring(0,8);
            new AlertDialog.Builder(app).setTitle(app.tr(R.string.retry)).setItems(list,(dialog,i)->{
                blocked.edit().remove(keys.get(i)).commit();
                synchronized(this){nextPrompt=0;}
            }).setNegativeButton(app.tr(R.string.cancel),null).show();
        });
        if(ids.isEmpty())b.setMessage(app.tr(R.string.pair_help));
        else b.setItems(labels,(dialog,i)->new AlertDialog.Builder(app).setTitle(app.tr(R.string.revoke_title))
            .setMessage(labels[i]).setPositiveButton(app.tr(R.string.revoke),(d,w)->revoke(ids.get(i))).setNegativeButton(app.tr(R.string.cancel),null).show());
        b.setNegativeButton(app.tr(R.string.close),null).show();
    }
}
