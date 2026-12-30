# Use a VS x64 developer shell and a separate Electron 37 test kit.
param([Parameter(Mandatory)][string]$Electron,
      [Parameter(Mandatory)][string]$Runner,
      [Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
$base=(Resolve-Path "$PSScriptRoot/../..").Path
$dir=(New-Item -ItemType Directory -Path $OutputDirectory).FullName
$kit=(Resolve-Path -LiteralPath $Electron).Path
$desktop=(Resolve-Path -LiteralPath $Runner).Path
Copy-Item "$PSScriptRoot/test.cjs" "$dir/test.cjs"
$d="$env:windir\Microsoft.NET\Framework64\v4.0.30319"
& "$d/csc.exe" /nologo "/out:$dir\Walk.exe" "/r:$d\WPF\UIAutomationClient.dll" "/r:$d\WPF\UIAutomationTypes.dll" "/r:$d\WPF\WindowsBase.dll" "$PSScriptRoot\Walk.cs"
if ($LASTEXITCODE) {throw 'Reader build'}
& cl.exe /nologo /std:c++20 /MD /EHsc /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /DUNICODE /D_UNICODE /DNOMINMAX "/I$base" /LD "/Fo:$dir/test.obj" "$PSScriptRoot/test.cpp" /link user32.lib gdi32.lib comctl32.lib advapi32.lib dwmapi.lib ole32.lib oleacc.lib oleaut32.lib windowsapp.lib "/IMPLIB:$dir/test.lib" "/OUT:$dir/test.node"
if ($LASTEXITCODE){throw 'Node-API module build'}
foreach ($case in 'uia-complete','legacy-complete'){
 $null=New-Item -ItemType Directory "$dir/$case/profile" -Force
 & $desktop --inactive --timeout-ms 60000 --startup-desktop $kit "$dir/test.cjs" "--case=$case" *> "$dir/$case/desktop.log"
 if ($LASTEXITCODE) {throw "Test failed $case"}
}
python -B "$PSScriptRoot/verify.py" $dir
if ($LASTEXITCODE) {throw 'Role verification failed'}
