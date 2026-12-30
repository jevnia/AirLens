param([switch]$SkipPublish)
$ErrorActionPreference="Stop"
Set-Location $PSScriptRoot
if(!$SkipPublish){
    $oldPath=$env:PATH
    $oldLib=$env:LIB
    $options=@()
    if(Test-Path 'build/aot-tools/bin/Hostx64/x64/link.exe'){
        $root=(Resolve-Path 'build/aot-tools').Path
        $env:PATH="$root\bin\Hostx64\x64;$env:PATH"
        $env:LIB="$root\lib\x64;$root\sdk\um;$root\sdk\ucrt"
        $options+='-p:IlcUseEnvironmentalTools=true'
    }
    Push-Location windows/ControlCenter
    try{
        dotnet publish @options -c Release -r win-x64 -o ../../build/control-aot --nologo
        if($LASTEXITCODE){throw 'Native AOT publish failed'}
    }finally{
        Pop-Location
        $env:PATH=$oldPath
        $env:LIB=$oldLib
    }
}
$nativeFiles='av_libglesv2.dll','libSkiaSharp.dll','libHarfBuzzSharp.dll','AirLens-Control.exe'
foreach($file in $nativeFiles){
    Copy-Item -LiteralPath "build/control-aot/$file" -Destination "build/$file" -Force
}
$csc="$env:SystemRoot\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
& $csc /nologo /reference:Microsoft.CSharp.dll /codepage:65001 /platform:x64 /target:winexe /define:UNINSTALLER /win32icon:windows\ControlCenter\AirLens.ico /out:build\AirLens-Uninstall.exe windows\Setup.cs windows\ControlCenter\UiLanguage.cs
if($LASTEXITCODE){throw 'Failed to build uninstaller'}
$files=@('AirLens-Uninstall.exe','AirLensMF.dll','SystemCamera.exe','AirLens-Engine.dll','AirLens-Preview.exe')+$nativeFiles
$resources=foreach($file in $files){
    if($file -eq 'AirLens-Preview.exe'){"/resource:build\preview\$file,$file"}
    else{"/resource:build\$file,$file"}
}
& $csc /nologo /reference:Microsoft.CSharp.dll /codepage:65001 /platform:x64 /target:winexe /win32icon:windows\ControlCenter\AirLens.ico @resources /out:build\AirLens-Setup.exe windows\Setup.cs windows\ControlCenter\UiLanguage.cs
if($LASTEXITCODE){throw 'Failed to build setup'}
Get-FileHash build\AirLens-Setup.exe | Select-Object -ExpandProperty Hash
