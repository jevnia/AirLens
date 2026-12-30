# Offline checks on a Windows runner, without registering a device or accessing a camera.
$ErrorActionPreference='Stop'
Set-Location (Split-Path $PSScriptRoot)
$version=([xml](Get-Content -Raw windows/ControlCenter/AirLens-Control.csproj)).Project.PropertyGroup.Version
$files=@('AirLens-Setup.exe','AirLens-Uninstall.exe','AirLens-Control.exe','AirLens-Engine.dll',
         'AirLensMF.dll','SystemCamera.exe','preview/AirLens-Preview.exe')
foreach($name in $files){
    $file=Get-Item -LiteralPath "build/$name"
    if($file.VersionInfo.ProductVersion -ne $version){throw "Unexpected version for $name"}
    $r=[IO.BinaryReader]::new($file.OpenRead())
    try{
        $r.BaseStream.Position=0x3c
        $r.BaseStream.Position=$r.ReadInt32()
        if($r.ReadUInt32() -ne 0x4550 -or $r.ReadUInt16() -ne 0x8664){throw "Invalid x64 PE header for $name"}
    }finally{$r.Dispose()}
}
$setup=[Reflection.Assembly]::Load([IO.File]::ReadAllBytes((Resolve-Path build/AirLens-Setup.exe).Path))
$names=$setup.GetManifestResourceNames()
foreach($file in $files[1..6]){
    if($names -cnotcontains (Split-Path -Leaf $file)){throw "Installer missing $file"}
}
if($names -contains 'AirLensDS.dll'){throw 'Unexpected legacy driver'}
'Verified Windows x64 product versions, executable headers and setup resources.'
