param([switch]$DropProbe,[switch]$FirstUse,[switch]$Engine,[switch]$Preview,[switch]$Probe,[switch]$Reconnect,[switch]$FormatProbe)
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
New-Item -ItemType Directory -Force build | Out-Null
$zig=$env:ZIG_EXE ?? (Get-Command zig -ErrorAction SilentlyContinue).Source
if(!$zig){throw 'Install Zig 0.13 on PATH or set ZIG_EXE to the full path to zig.exe.'}
$env:ZIG_GLOBAL_CACHE_DIR="$PWD\build\zig-cache"
$env:ZIG_LOCAL_CACHE_DIR="$PWD\build\zig-local"
$common=@('cc','-target','x86_64-windows-gnu','-std=c++17','-x','c++','-fno-exceptions','-fno-rtti','-O2')
$libs=@('-lws2_32','-liphlpapi','-lole32','-ladvapi32','-lwinhttp','-lncrypt','-lbcrypt','-lcrypt32','-luuid','-lmfplat','-lmfuuid','-lksguid','-ld3d11','-ldxguid')
if($DropProbe){
  & $zig @common windows/DropProbe.cpp -o build/DropProbe.exe @libs -lmf -lmfreadwrite
  if($LASTEXITCODE){throw "drop probe build failed"}
  return
}
if($FirstUse){
  & $zig @common windows/FirstUse.cpp -o build/FirstUse.exe @libs -lmf
  if($LASTEXITCODE){throw "first-use test build failed"}
  return
}
if($FormatProbe){
  & $zig @common windows/FormatProbe.cpp -o build/FormatProbe.exe @libs -lmf -lmfreadwrite
  if($LASTEXITCODE){throw "format probe build failed"}
  return
}
if(!$Probe -and !$Reconnect){
  if($Engine -or !$Preview){
    & $zig rc /fo build/CameraDll.res windows/AirLens.rc
    if($LASTEXITCODE){throw "DLL version resource failed"}
  }
  if(!$Engine){
    & $zig rc /d CAMERA_APP /fo build/CameraApp.res windows/AirLens.rc
    if($LASTEXITCODE){throw "application version resource failed"}
  }
}
if($Engine){
  & $zig @common -shared windows/Engine.cpp -x none build/CameraDll.res -o build/AirLens-Engine.dll @libs -ldxgi -ld3dcompiler_47 -ldwmapi -lgdi32 -luser32 -lmf -lmfreadwrite
  if($LASTEXITCODE){throw "control center engine build failed"}
  return
}
if($Preview){
  New-Item -ItemType Directory -Force build/preview | Out-Null
  & $zig @common windows/Preview.cpp -x none build/CameraApp.res -o build/preview/AirLens-Preview.exe @libs -ldxgi -ld3dcompiler_47 -ldwmapi -lgdi32 -luser32 -lshell32 '-Wl,--subsystem,windows'
  if($LASTEXITCODE){throw "preview build failed"}
  return
}
if($Reconnect){
  & $zig @common windows/Reconnect.cpp -o build/Reconnect.exe @libs -lmf
  if($LASTEXITCODE){throw "reconnect probe build failed"}
  return
}
if($Probe){
  & $zig @common windows/Probe.cpp -o build/Probe.exe @libs
  if($LASTEXITCODE){throw "probe build failed"}
  return
}

& $zig @common windows/SystemCamera.cpp -x none build/CameraApp.res -o build/SystemCamera.exe @libs -lmf
if($LASTEXITCODE){throw "helper build failed"}
& $zig @common -shared windows/Native.cpp -x none build/CameraDll.res -o build/AirLensMF.dll @libs
if($LASTEXITCODE){throw "MF build failed"}
