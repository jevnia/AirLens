param([string]$Sdk=($env:ANDROID_HOME ?? $env:ANDROID_SDK_ROOT ?? (Join-Path $env:LOCALAPPDATA 'Android\Sdk')))
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
Set-Location $PSScriptRoot
$dir='build/geometry-test'
$jar=Join-Path $Sdk 'platforms/android-35/android.jar'
New-Item -ItemType Directory -Force $dir | Out-Null
@"
package com.local.airlens;
public class GeometryTest {
    static void check(float a, float b) {
        if(!(Math.abs(a-b)<1e-6f)) throw new AssertionError(a+" != "+b);
    }
    public static void main(String[] args) {
        // Four rotations plus mirrors. Preserve asymmetric sampling insets.
        int cases=0;
        for(boolean swap:new boolean[]{false,true})
        for(int sx:new int[]{-1,1}) for(int sy:new int[]{-1,1}) {
            float[] m=new float[16];
            m[swap?4:0]=sx*.96f;
            m[swap?1:5]=sy*.92f;
            m[10]=m[15]=1;
            m[12]=.01f+(sx<0?.96f:0);
            m[13]=.03f+(sy<0?.92f:0);
            FullFrame.sensorAxes(m);
            for(int x=0;x<=1;x++) for(int y=0;y<=1;y++) {
                check(m[0]*x+m[4]*y+m[12],.01f+.96f*x);
                check(m[1]*x+m[5]*y+m[13],.03f+.92f*(1-y));
            }
            for(int angle:new int[]{0,90,180,270}){
                float[] t=m.clone();
                FullFrame.rotate(t,angle);
                for(int x=0;x<=1;x++)for(int y=0;y<=1;y++){
                    int u=x,v=y;
                    for(int i=0;i<angle;i+=90){int tmp=u;u=1-v;v=tmp;}
                    check(t[0]*x+t[4]*y+t[12],.01f+.96f*u);
                    check(t[1]*x+t[5]*y+t[13],.03f+.92f*(1-v));
                }
                for(int[] size:new int[][]{{1920,1080},{1280,720},{3840,2160},{1440,1080},
                       {1080,1440},{1080,1920},{720,1280},{2160,2880}}){
                    int w=size[0],h=size[1];
                    int aw=FullFrame.activeWidth(w,h,angle),ah=FullFrame.activeHeight(w,h,angle);
                    check(aw/(float)ah,angle%180==0?4f/3:3f/4);
                    if(aw>w||ah>h||(aw<w&&ah<h)||((w-aw)%2)!=0||((h-ah)%2)!=0)throw new AssertionError();
                }
                cases++;
            }
        }
        check(FullFrame.quadrant(0,52),0);
        check(FullFrame.quadrant(0,56),90);
        check(FullFrame.quadrant(270,-1),270);
        check(FullFrame.quadrant(0,359),0);
        for(int device:new int[]{0,90,180,270}){
            check(FullFrame.follow(90,false,device),(90+device)%360);
            check(FullFrame.follow(270,true,device),(630-device)%360);
        }
        System.out.println("Verified sensor axes and sampling rectangle: "+cases+" transforms");
    }
}
"@ | Set-Content -Encoding utf8 "$dir/GeometryTest.java"
javac -encoding UTF-8 --release 8 -classpath $jar -d $dir android/FullFrame.java "$dir/GeometryTest.java"
java -classpath "$dir;$jar" com.local.airlens.GeometryTest
