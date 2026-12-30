param([Parameter(Mandatory)][string]$Runner)
$ErrorActionPreference='Stop'
$root=Split-Path (Split-Path $PSScriptRoot)
$sdk=Join-Path $root 'out/webview2-sdk'
$dir=(New-Item -ItemType Directory -Path (Join-Path $root "out/webview2-title-$(Get-Date -Format yyyyMMdd-HHmmss)")).FullName
$page=(New-Item -ItemType Directory -Path "$dir/page").FullName
Copy-Item -LiteralPath "$root/dom-title-layout.mjs","$PSScriptRoot/check.js","$PSScriptRoot/index.html" -Destination $page
Copy-Item -LiteralPath "$sdk/lib/net462/Microsoft.Web.WebView2.Core.dll","$sdk/lib/net462/Microsoft.Web.WebView2.WinForms.dll","$sdk/build/native/x64/WebView2Loader.dll" -Destination $dir
& "$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo /platform:x64 /target:winexe "/out:$dir\TitleCheck.exe" "/reference:$dir\Microsoft.Web.WebView2.Core.dll" "/reference:$dir\Microsoft.Web.WebView2.WinForms.dll" "$PSScriptRoot\TitleCheck.cs"
if ($LASTEXITCODE) { throw 'Compilation failed' }
$dir
& $Runner --inactive --timeout-ms 18000 --startup-desktop "$dir\TitleCheck.exe"
$result=$LASTEXITCODE
Get-Content "$dir/events.log"
if ($result -or (Get-Content "$dir/events.log" -Tail 1) -ne 'done') {throw "WebView2 title check failed ($result)"}
