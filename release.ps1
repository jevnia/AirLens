param([string]$Sdk=($env:ANDROID_HOME ?? $env:ANDROID_SDK_ROOT ?? (Join-Path $env:LOCALAPPDATA 'Android\Sdk')))
# PowerShell 7. Package only verified release assets. Does not register a camera.
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$manifest=([xml](Get-Content -Raw android/AndroidManifest.xml)).manifest
$version=$manifest.versionName
$code=$manifest.versionCode
if($version -notmatch '^\d+\.\d+\.\d+$' -or $code -notmatch '^[1-9]\d*$'){throw 'Invalid application version'}
if($env:GITHUB_ACTIONS -eq 'true'){
    if($env:RELEASE_TAG -cne "v$version"){throw 'Release tag mismatch'}
    if($env:GITHUB_REF -cne "refs/tags/v$version" -and !(
        $env:GITHUB_REF -ceq 'refs/tags/v1.0.1' -and $version -ceq '1.0.0' -and
        (git rev-parse HEAD) -ceq 'b6675041e80b6c86d8634b46132a42c2d3dc8511'
    )){throw 'Workflow tag mismatch'}
}
$setup='build\AirLens-Setup.exe'
$payload=@('build\AirLens-Uninstall.exe','build\AirLensMF.dll','build\AirLens-Engine.dll',
    'build\SystemCamera.exe','build\AirLens-Control.exe','build\preview\AirLens-Preview.exe',
    'build\av_libglesv2.dll','build\libHarfBuzzSharp.dll','build\libSkiaSharp.dll')
$assembly=[Reflection.Assembly]::Load([IO.File]::ReadAllBytes((Resolve-Path $setup).Path))
if($assembly.GetManifestResourceNames().Count -ne $payload.Count){throw 'Unexpected payload count'}
foreach($path in $payload){
    $file=Get-Item -LiteralPath $path
    $stream=$assembly.GetManifestResourceStream($file.Name)
    if(!$stream){throw "Missing resource $path"}
    try{
        if((Get-FileHash -InputStream $stream).Hash -ne (Get-FileHash -LiteralPath $file.FullName).Hash){throw "Payload mismatch $path"}
    }finally{$stream.Dispose()}
    "Verified resource $($file.Name)"
}
foreach($path in @($setup)+$payload[0..5]){
    if((Get-Item -LiteralPath $path).VersionInfo.ProductVersion -ne $version){throw "Version mismatch $path"}
}
$tools=Join-Path $Sdk 'build-tools\35.0.0'
& "$tools\apksigner.bat" verify AirLens.apk
if($LASTEXITCODE){throw 'APK signature check failed'}
$apk=& "$tools\aapt.exe" dump badging AirLens.apk
if($LASTEXITCODE -or $apk[0] -notlike "*name='com.local.airlens' versionCode='$code' versionName='$version'*"){throw 'APK version mismatch'}
$files=@('AirLens.apk',$setup,'build\AirLens-Uninstall.exe','LICENSE','README.md','README.zh-CN.md','docs/Preview.md','docs/Latency.md')
if($version -eq '1.0.0'){$files=$files -ne 'README.zh-CN.md'}
$out="AirLens-$version.zip"
$target=[IO.File]::Open((Join-Path $PWD $out),[IO.FileMode]::Create)
try{
    $zip=[IO.Compression.ZipArchive]::new($target,[IO.Compression.ZipArchiveMode]::Create)
    try{
        foreach($file in $files){
            $name=if($file.StartsWith('docs/')){$file}else{Split-Path $file -Leaf}
            [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,(Resolve-Path $file).Path,$name)|Out-Null
        }
    }finally{$zip.Dispose()}
}finally{$target.Dispose()}
$archive=[IO.Compression.ZipFile]::OpenRead((Resolve-Path $out).Path)
try{
    if($archive.Entries.Count -ne $files.Count){throw 'Unexpected archive contents'}
    foreach($file in $files){
        $name=if($file.StartsWith('docs/')){$file}else{Split-Path $file -Leaf}
        $entry=$archive.GetEntry($name)
        $stream=$entry.Open()
        try{
            if((Get-FileHash -InputStream $stream).Hash -ne (Get-FileHash -LiteralPath $file).Hash){throw "Archive mismatch $file"}
            "Verified archive file $($entry.Name)"
        }finally{$stream.Dispose()}
    }
}finally{$archive.Dispose()}
$sums=foreach($file in @($out,$setup,'build/AirLens-Uninstall.exe','AirLens.apk')){
    (Get-FileHash -LiteralPath $file).Hash.ToLowerInvariant()+'  '+(Split-Path -Leaf $file)
}
Set-Content -LiteralPath build/SHA256SUMS.txt -Value $sums -Encoding ascii
$sums
