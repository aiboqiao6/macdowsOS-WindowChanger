# Run in a dedicated PowerShell process. Use only the matching UI runtime,
# never the host executable, plugins, callbacks or existing profile.
param(
    [Parameter(Mandatory)][string]$Inventory,
    [Parameter(Mandatory)][string]$Fixture,
    [Parameter(Mandatory)][string]$Runner,
    [Parameter(Mandatory)][string]$Output,
    [switch]$Native,
    [switch]$Browser,
    [switch]$Renamed,
    [string]$Adapter,
    [string]$Controller
)
$ErrorActionPreference='Stop'
$entry = @((Get-Content -LiteralPath $Inventory -Raw | ConvertFrom-Json).entries |
    Where-Object { $_.runtimeVersion -like '85.3.13+gcd6cbe0+*' -and $_.machine -eq 'I386' })
if ($entry.Count -ne 1 -or $entry[0].runtimeHash -ne '084830C0D3EBD64EACB75BD9E07FD0DEE6FCBFA522A814FDABEFC582C679C894') {
    throw 'Use the recorded 32-bit CEF 85.3.13 inventory'
}
$from = Split-Path -Parent $entry[0].runtime
$exe = (Resolve-Path -LiteralPath $Fixture).Path
$run = (Resolve-Path -LiteralPath $Runner).Path
$root = (New-Item -ItemType Directory -Path $Output).FullName
$runtime = (New-Item -ItemType Directory -Path "$root/runtime").FullName
$profile = Join-Path $root 'profile'
# Create the profile with its label in one step, as in InstalledWindowProbe.
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class CefProfile {
    [StructLayout(LayoutKind.Sequential)]
    struct Attributes { public int size; public IntPtr descriptor; public int inherit; }
    [DllImport("advapi32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool ConvertStringSecurityDescriptorToSecurityDescriptor(string raw, uint version, out IntPtr sd, IntPtr bytes);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool CreateDirectory(string path, ref Attributes attributes);
    [DllImport("kernel32.dll")]
    static extern IntPtr LocalFree(IntPtr p);
    public static void Create(string path) {
        var a = new Attributes { size = Marshal.SizeOf(typeof(Attributes)) };
        if (!ConvertStringSecurityDescriptorToSecurityDescriptor("S:(ML;OICI;NW;;;LW)", 1, out a.descriptor, IntPtr.Zero))
            throw new System.ComponentModel.Win32Exception();
        try { if (!CreateDirectory(path, ref a)) throw new System.ComponentModel.Win32Exception(); }
        finally { LocalFree(a.descriptor); }
    }
}
"@
[CefProfile]::Create($profile)
$cefName = if ($Renamed) { 'ViewsRuntime.dll' } else { 'libcef.dll' }
Copy-Item -LiteralPath "$from/libcef.dll" -Destination "$runtime/$cefName"
foreach ($name in 'chrome_elf.dll','icudtl.dat','snapshot_blob.bin','v8_context_snapshot.bin',
    'cef.pak','cef_100_percent.pak','cef_200_percent.pak','cef_extensions.pak','devtools_resources.pak') {
    Copy-Item -LiteralPath "$from/$name" -Destination $runtime
}
New-Item -ItemType Directory -Path "$runtime/locales" | Out-Null
foreach ($locale in 'en-US','zh-CN') {
    Copy-Item -LiteralPath "$from/locales/$locale.pak" -Destination "$runtime/locales"
}
if ((Get-FileHash "$runtime/$cefName").Hash -ne $entry[0].runtimeHash) {throw 'Local CEF changed'}
Copy-Item -LiteralPath $exe -Destination "$runtime/CefViewsCaption.exe"
if ($Adapter) {
    if (!$Native) {throw "Specify -Native for the USER32 adapter"}
    Copy-Item -LiteralPath $Adapter -Destination "$runtime/FrameTest.dll"
}
Get-ChildItem -LiteralPath $runtime -File -Recurse | ForEach-Object {
    [ordered]@{file=$_.Name;sha256=(Get-FileHash -LiteralPath $_.FullName).Hash}
} | ConvertTo-Json | Set-Content "$root/files.json" -Encoding utf8
$env:WC_CEF_LOW_TEST='1'
if (!$Controller) { $env:USERPROFILE=$env:HOME=$env:TEMP=$env:TMP=$env:APPDATA=$env:LOCALAPPDATA=$profile }
Push-Location -LiteralPath $profile
try {
    $mode = @()
    if ($Native) { $mode += "--native-test" }
    if ($Renamed) { $mode += "--renamed-runtime" }
    if ($Browser) {
        if (!$Native) { throw "Browser requires -Native" }
        $mode += @("--browser-test", "--single-process", "--disable-features=NetworkService")
    }
    if ($Adapter) { $mode += "--check-frame" }
    $entryPoint = @("$runtime/CefViewsCaption.exe")
    if ($Controller) {
        if (!$Native -or $Adapter) {throw "Use -Native and exactly one driver"}
        $entryPoint = @((Get-Command python).Source, "$PSScriptRoot/check-frame.py", $Controller, $root) + $entryPoint
        $mode += "--auto-frame"
    }
    & $run --inactive --timeout-ms 20000 --startup-desktop @entryPoint @mode --disable-gpu --disable-background-networking --disable-extensions --disable-component-update --disable-plugins --disable-software-rasterizer "--user-data-dir=$profile" *> "$root/desktop.log"
    $rc = $LASTEXITCODE
} finally { Pop-Location }
Get-Content "$root/desktop.log" | Select-String 'FAIL|checks=|exit=|low integrity|^CEF |load error'
if ($rc) {throw "CEF host returned $rc"}
if ($Native -and !(Select-String -Path "$root/desktop.log" -SimpleMatch "PASS default frame closed")) {
    throw "Requested default Views frame was not exercised"
}
if (($Controller -or $Adapter) -and !(Select-String -Path "$root/desktop.log" -SimpleMatch "PASS minimize by yellow")) {
    throw "Requested lamp commands were not exercised"
}

if ($Browser -and !(Select-String -Path "$root/desktop.log" -SimpleMatch "PASS offline reload preserves browser and frame")) {
    throw "Requested BrowserView did not survive reload"
}
