#requires -Version 7.5
# Read only public Flutter view APIs. An export alone says nothing about use.
param([Parameter(Mandatory)][string]$Folder, [string]$Dumpbin)
$ErrorActionPreference='Stop'
if (!$Dumpbin) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $Dumpbin = Get-ChildItem "$vs\VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe" -File |
        Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
}
if (!$Dumpbin -or !(Test-Path -LiteralPath $Dumpbin -PathType Leaf)) { throw 'Visual Studio dumpbin required' }
$inventory = Get-Content -LiteralPath (Join-Path $Folder 'flutter-titles.json') -Raw | ConvertFrom-Json
$results = @{}
$records = foreach ($item in $inventory.records) {
    if ((Get-FileHash -LiteralPath $item.snapshot).Hash -ne $item.snapshotSha256) {
        throw "Stale Flutter inventory for $($item.entry)"
    }
    $root = Split-Path -LiteralPath $item.entry
    $modules = foreach ($path in @($item.entry, (Join-Path $root 'window_manager_plugin.dll'),
                                  (Join-Path $root 'window_ext_plugin.dll'), (Join-Path $root 'flutter_windows.dll'))) {
        if (!(Test-Path -LiteralPath $path -PathType Leaf)) {
            if ((Split-Path -Leaf $path) -eq 'window_ext_plugin.dll') { continue }
            throw "Missing module $path"
        }
        $hash = (Get-FileHash -LiteralPath $path).Hash.ToLowerInvariant()
        $mode = if ((Split-Path -Leaf $path) -eq 'flutter_windows.dll') { 'exports' } else { 'imports' }
        $key = "$mode/$hash"
        if (!$results.ContainsKey($key)) {
            $symbols = & $Dumpbin /nologo "/$mode" $path
            if ($LASTEXITCODE) { throw "Cannot read $mode for $path" }
            $names = foreach ($line in $symbols) {
                if ($line -match '\b(FlutterDesktop\w*(?:View|Window)\w*|FlutterDesktopEngine(?:Create|Run|Destroy))\b') {
                    $Matches[1]
                }
            }
            $results[$key] = @($names | Sort-Object -Unique)
        }
        [ordered]@{ module=(Split-Path -Leaf $path); sha256=$hash; table=$mode; symbols=$results[$key] }
    }
    [ordered]@{ entry=$item.entry; snapshotSha256=$item.snapshotSha256; modules=@($modules) }
}
[ordered]@{ distinctModuleTables=$results.Count; records=@($records) } | ConvertTo-Json -Depth 7 |
    Set-Content -LiteralPath (Join-Path $Folder 'flutter-view-roles.json') -Encoding utf8
