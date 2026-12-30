# Exercise the installed standard KS and authenticated direct interfaces without opening a stream.
# Keep the original setting. Only run when the camera is idle.
Set-Location $PSScriptRoot
$ErrorActionPreference='Stop';Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public class AirRoll {
 [DllImport(@"$env:ProgramFiles\AirLens\AirLens-Engine.dll")] static extern int ParameterCall(int kind,int prop,int value,int flags,[Out] int[] result);
 public static string Run(int kind,int value,int flags) {
  int[] p=new int[7]; int hr=ParameterCall(kind,2,value,flags,p);
  if(hr!=0)throw new Exception(hr.ToString("X8"));
  return String.Join(" ",p);
 }
}
"@

$state=.\build\SystemCamera.exe api /status
if($LASTEXITCODE -or !$state -or $state -notlike "idle *"){throw "Camera unavailable or in use"}
$original=([AirRoll]::Run(0,0,0)).Split(' ')
try {
    foreach($kind in 0,2){
        foreach($angle in 0,90,180,-90,-180){
            $expected=if($angle -eq -180){180}else{$angle}
            $written=[AirRoll]::Run($kind,$angle,2)
            $read=[AirRoll]::Run((2-$kind),0,0)
            if($written -ne "-180 180 90 0 3 $expected 2" -or $written -ne $read){throw "Roll mismatch $written / $read"}
        }
        if([AirRoll]::Run($kind,0,1) -notmatch ' 1$' -or [AirRoll]::Run((2-$kind),0,0) -notmatch ' 1$'){throw 'Auto mode not enabled'}
        "Roll get/set, cross-interface readback and auto passed for $kind"
    }
}finally{
    [AirRoll]::Run(0,[int]$original[5],[int]$original[6])
}
