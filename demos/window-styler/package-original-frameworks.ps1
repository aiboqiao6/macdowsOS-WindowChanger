param(
    [ValidateSet('Debug','Release')][string]$Configuration='Release',
    [string]$OutputDirectory,
    [string]$X64BuildDirectory,
    [string]$X86BuildDirectory
)
$ErrorActionPreference='Stop'
if (-not $OutputDirectory) { $OutputDirectory=Join-Path $PSScriptRoot 'out\WindowChanger-v42' }
if (-not $X64BuildDirectory) { $X64BuildDirectory=Join-Path $PSScriptRoot 'out\vs-x64' }
if (-not $X86BuildDirectory) { $X86BuildDirectory=Join-Path $PSScriptRoot 'out\vs-Win32' }
$OutputDirectory=[IO.Path]::GetFullPath($OutputDirectory)
if ((Test-Path -LiteralPath $OutputDirectory) -and @(Get-ChildItem -LiteralPath $OutputDirectory -Force).Count -ne 0) {
    throw 'Use a new or empty package directory so previous runtime files cannot enter this package.'
}
# A failed Win32 validation must leave no partial x64 package.
. (Join-Path $PSScriptRoot 'package-title-registry.ps1')
$plans=@{
    x64 = Get-TitleRuntimePlan $X64BuildDirectory x64 $Configuration
    Win32 = Get-TitleRuntimePlan $X86BuildDirectory x86 $Configuration
}
[void](New-Item -ItemType Directory -Force -Path $OutputDirectory)
$features=[Collections.Generic.List[object]]::new()
foreach ($architecture in @('x64','Win32')) {
    $destination = if ($architecture -eq 'x64') { $OutputDirectory } else { Join-Path $OutputDirectory 'x86' }
    $native = if ($architecture -eq 'x64') { 'x64' } else { 'x86' }
    Copy-TitleRuntime $plans[$architecture] $native $destination
    $ids=$plans[$architecture].Ids
    $features.Add([pscustomobject]@{architecture=$architecture;adapterIds=$ids;qt=($ids -contains 256);winui3Native=($ids -contains 266)})
}
$features | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $OutputDirectory 'runtime-features.json') -Encoding utf8
@(
    '# WindowChanger'
    ''
    '此包包含两个架构的控制器和运行库。使用 WindowStyler.exe 启动，保留相邻的 x86 目录。'
    '可用适配器按架构列在 adapters.ini 中。只有找到兼容的原标题布局时才接管窗口按钮。'
    '本包不含独立的 Qt Quick 前端和宿主接入组件。完整分发包请使用 package-universal.ps1 构建。'
) | Set-Content -LiteralPath (Join-Path $OutputDirectory 'README.md') -Encoding utf8
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\..\LICENSE.txt') -Destination $OutputDirectory -Force
[void](New-Item -ItemType Directory -Force -Path (Join-Path $OutputDirectory 'third_party'))
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'third_party\minhook\LICENSE.txt') -Destination (Join-Path $OutputDirectory 'third_party\minhook-LICENSE.txt') -Force
$manifest=Get-ChildItem -LiteralPath $OutputDirectory -Recurse -File | Where-Object Name -ne 'runtime-manifest.json' |
    ForEach-Object { [pscustomobject]@{file=$_.FullName.Substring($OutputDirectory.Length+1);bytes=$_.Length;sha256=(Get-FileHash -LiteralPath $_.FullName).Hash} }
$manifest | ConvertTo-Json -Depth 4 | Out-File (Join-Path $OutputDirectory 'runtime-manifest.json') -Encoding utf8
$archive=$OutputDirectory+'.zip'
Compress-Archive -LiteralPath $OutputDirectory -DestinationPath $archive -Force
"Runtime: $OutputDirectory"
"Archive: $archive"
