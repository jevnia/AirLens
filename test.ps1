param(
    [ValidateRange(30,5000)][int]$Frames=220,
    [switch]$AllProfiles,
    [switch]$AutoOnly
)
# No system registration or camera UI. No second client may take over an active stream.
$ErrorActionPreference='Stop'
$probe=Join-Path $PSScriptRoot 'build/Probe.exe'
if(!(Test-Path -LiteralPath $probe)){throw 'Build with ./build.ps1 -Probe first.'}
$previous=$env:AIRLENS_TEST_AUTO
try {
    if($AutoOnly){$env:AIRLENS_TEST_AUTO='1'}
    & $probe discover
    if($LASTEXITCODE){throw 'Discovery failed. Check pairing and Wi-Fi.'}
    & $probe wrong-id
    if($LASTEXITCODE){throw 'Device identity test failed.'}
    $profiles=if($AllProfiles){'fast','balanced','quality','stall'}else{'trace'}
    foreach($preset in $profiles){
        Write-Output "1080p30 $preset"
        & $probe 0 $Frames $preset
        if($LASTEXITCODE -eq 3){throw 'Camera busy or unavailable. Test stopped.'}
        if($LASTEXITCODE){throw "Probe failed ($LASTEXITCODE)"}
        Start-Sleep -Milliseconds 1200
    }
}finally{
    $env:AIRLENS_TEST_AUTO=$previous
}
