param([switch]$Unsigned,[string]$Sdk=($env:ANDROID_HOME ?? $env:ANDROID_SDK_ROOT ?? (Join-Path $env:LOCALAPPDATA 'Android\Sdk')))
$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true
Set-Location $PSScriptRoot
foreach ($folder in 'state','build/v3-gen','build/v3-classes','build/v3-dex') {
  New-Item -ItemType Directory -Path $folder -Force | Out-Null
}
$env:JAVA_HOME = Split-Path (Split-Path (Get-Command javac).Source)
$tools = Join-Path $Sdk 'build-tools\35.0.0'
$jar = Join-Path $Sdk 'platforms\android-35\android.jar'
& "$tools\aapt2.exe" compile --dir android/res -o build/icons.zip
& "$tools\aapt2.exe" link build/icons.zip --java build/v3-gen -o build/base.apk -I $jar --manifest android/AndroidManifest.xml
$sources = Get-ChildItem android -Filter *.java | Select-Object -ExpandProperty FullName
javac -encoding UTF-8 --release 8 -classpath $jar -d build/v3-classes build/v3-gen/com/local/airlens/R.java $sources
$classes = Get-ChildItem build/v3-classes -Recurse -Filter *.class | Select-Object -ExpandProperty FullName
& "$tools\d8.bat" --lib $jar --min-api 26 --output build/v3-dex $classes
jar uf build/base.apk -C build/v3-dex classes.dex
& "$tools\zipalign.exe" -f 4 build/base.apk build/aligned.apk
if($Unsigned){return}
if($env:CI){throw 'Use -Unsigned for CI and sign only in the release environment.'}
if (!(Test-Path state/signing.p12)) {
    $env:AIR_PASS = [Convert]::ToHexString([Security.Cryptography.RandomNumberGenerator]::GetBytes(24))
    Set-Content state/signing.pass $env:AIR_PASS -NoNewline
    keytool -genkeypair -alias airlens -keyalg RSA -keysize 3072 -validity 3650 -dname "CN=AirLens Local" -keystore state/signing.p12 -storepass:env AIR_PASS
}
$env:AIR_PASS = (Get-Content state/signing.pass -Raw).Trim()
& "$tools\apksigner.bat" sign --ks state/signing.p12 --ks-pass env:AIR_PASS --out AirLens.apk build/aligned.apk
& "$tools\apksigner.bat" verify AirLens.apk
Remove-Item Env:AIR_PASS
