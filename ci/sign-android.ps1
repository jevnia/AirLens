# Runs only in the restricted release environment. No signing state is kept in the checkout.
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
Set-Location (Split-Path $PSScriptRoot)
if($env:GITHUB_ACTIONS -ne 'true' -or $env:GITHUB_REF -notmatch '^refs/tags/v\d+\.\d+\.\d+$'){
    throw 'Expected a version tag in GitHub Actions.'
}
if(!$env:ANDROID_KEYSTORE_BASE64 -or !$env:ANDROID_KEYSTORE_PASSWORD -or !$env:ANDROID_KEY_ALIAS){
    throw 'Release signing secrets are missing.'
}
$signer=Join-Path $env:ANDROID_HOME 'build-tools\35.0.0\apksigner.bat'
$temporary=Join-Path $env:RUNNER_TEMP ([guid]::NewGuid().ToString('N')+'.p12')
try {
    [IO.File]::WriteAllBytes($temporary,[Convert]::FromBase64String($env:ANDROID_KEYSTORE_BASE64))
    Remove-Item Env:ANDROID_KEYSTORE_BASE64
    & $signer sign --ks $temporary --ks-key-alias $env:ANDROID_KEY_ALIAS --ks-pass env:ANDROID_KEYSTORE_PASSWORD --out AirLens.apk build/aligned.apk
}finally{
    Remove-Item Env:ANDROID_KEYSTORE_PASSWORD,Env:ANDROID_KEY_ALIAS,Env:ANDROID_KEYSTORE_BASE64 -ErrorAction SilentlyContinue
    if(Test-Path -LiteralPath $temporary){Remove-Item -LiteralPath $temporary -Force}
}
$cert=& $signer verify --print-certs AirLens.apk
$expected='38cbd5fcbab36a4b12bcaa83070891368738db60b576d150a8a4c2440e1017ae'
if(!($cert -match "^Signer #1 certificate SHA-256 digest: $expected$")){throw 'Unexpected signing certificate'}
'Verified APK signature against the AirLens release certificate.'
