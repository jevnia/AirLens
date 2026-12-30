# Offline checks for matching resource names and argument positions.
$ErrorActionPreference='Stop'
Set-Location (Split-Path $PSScriptRoot)
function Get-TextArguments([string]$message) {
    ([regex]::Matches($message,'%\d+\$[dsf]|\{\d+[^}]*\}').Value | Sort-Object) -join ','
}
function Read-Strings([string]$folder){
    $table=[hashtable]::new([StringComparer]::Ordinal)
    foreach($entry in ([xml](Get-Content -Raw "android/res/$folder/strings.xml")).resources.string){
        if([string]::IsNullOrWhiteSpace($entry.InnerText)){throw "Missing text in $folder for $($entry.name)"}
        $table.Add($entry.name,(Get-TextArguments $entry.InnerText))
    }
    return $table
}
$en=Read-Strings 'values'
$zh=Read-Strings 'values-zh'
if(!$en.Count -or $en.Count -ne $zh.Count){throw 'Inconsistent Android string counts'}
foreach($name in $en.Keys){
    if(!$zh.ContainsKey($name) -or $en[$name] -cne $zh[$name]){throw "Android translation mismatch for $name"}
}
$count=0
foreach($line in (Get-Content windows/ControlCenter/UiText.cs)){
    if($line -notmatch 'public static string '){continue}
    if($line -notmatch 'UiLanguage\.Chinese \? "(.+?)" : "(.+?)"'){throw "Missing translation in $line"}
    $chinese=$Matches[1]
    $english=$Matches[2]
    if((Get-TextArguments $chinese) -cne (Get-TextArguments $english)){throw "Windows translation mismatch for $english"}
    $count++
}
if(!$count){throw 'Missing Windows translations'}
"Verified $($en.Count) Android and $count Windows translation pairs."
