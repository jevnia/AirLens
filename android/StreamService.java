package com.local.airlens;

import android.app.*;
import android.content.Intent;
import android.os.*;
import java.lang.ref.WeakReference;

// Started only by the visible activity. The session ends with its task.
public final class StreamService extends Service {
    static WeakReference<MainActivity> owner=new WeakReference<>(null);
    private static final String CHANNEL="camera";
    private static final int ID=23;
    public IBinder onBind(Intent intent){return null;}
    public int onStartCommand(Intent intent,int flags,int startId){
        MainActivity app=owner.get();
        if(app==null||!app.background||intent==null||"stop".equals(intent.getAction())){
            finishSession();return START_NOT_STICKY;
        }
        try{
            NotificationManager nm=getSystemService(NotificationManager.class);
            nm.createNotificationChannel(new NotificationChannel(CHANNEL,"无线摄像头",NotificationManager.IMPORTANCE_LOW));
            if(!nm.areNotificationsEnabled()||nm.getNotificationChannel(CHANNEL).getImportance()==NotificationManager.IMPORTANCE_NONE)
                throw new IllegalStateException("Notifications disabled");
            int immutable=PendingIntent.FLAG_IMMUTABLE|PendingIntent.FLAG_UPDATE_CURRENT;
            PendingIntent open=PendingIntent.getActivity(this,0,new Intent(this,MainActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP|Intent.FLAG_ACTIVITY_CLEAR_TOP),immutable);
            PendingIntent stop=PendingIntent.getService(this,1,new Intent(this,StreamService.class).setAction("stop"),immutable);
            Notification.Builder n=new Notification.Builder(this,CHANNEL)
                .setSmallIcon(android.R.drawable.ic_menu_camera).setContentTitle("AirLens · 后台推流已开启")
                .setContentText("允许指定电脑调用相机，点此返回").setContentIntent(open)
                .setOngoing(true).setOnlyAlertOnce(true).setCategory(Notification.CATEGORY_SERVICE)
                .addAction(new Notification.Action.Builder(null,"停止",stop).build());
            if(Build.VERSION.SDK_INT>=31)n.setForegroundServiceBehavior(Notification.FOREGROUND_SERVICE_IMMEDIATE);
            startForeground(ID,n.build());
            app.requestStreamPower();
        }catch(RuntimeException e){
            android.widget.Toast.makeText(this,"请允许相机及通知后再开启",android.widget.Toast.LENGTH_LONG).show();
            finishSession();
        }
        return START_NOT_STICKY;
    }
    private void finishSession(){
        MainActivity app=owner.get();
        if(app!=null)app.disableBackground();
        stopForeground(true);stopSelf();
    }
    public void onTaskRemoved(Intent root){finishSession();}
    public void onDestroy(){
        MainActivity app=owner.get();
        if(app!=null)app.endBackground();
        super.onDestroy();
    }
}
