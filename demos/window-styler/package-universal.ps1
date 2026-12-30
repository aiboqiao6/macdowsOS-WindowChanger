param(
    [string]$OutputDirectory = (Join-Path $PSScriptRoot 'out\WindowChanger-universal'),
    [string]$X64BuildDirectory = (Join-Path $PSScriptRoot 'out\vs-x64'),
    [string]$X86BuildDirectory = (Join-Path $PSScriptRoot 'out\vs-Win32'),
    [switch]$WithSwing,
    [switch]$WithSwingWindowPress = $true,
    [string]$QtRoot = 'C:/Qt/6.11.1/msvc2022_64'
)
$ErrorActionPreference = 'Stop'
$OutputDirectory = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $OutputDirectory) {
    if (-not (Test-Path -LiteralPath $OutputDirectory -PathType Container) -or
        @(Get-ChildItem -LiteralPath $OutputDirectory -Force).Count) {
        throw 'Use a new or empty output directory so stale hooks and research adapters cannot enter the package.'
    }
}
. (Join-Path $PSScriptRoot 'package-title-registry.ps1')
$plans = @{
    x64 = Get-TitleRuntimePlan $X64BuildDirectory x64
    x86 = Get-TitleRuntimePlan $X86BuildDirectory x86
}
[void](New-Item -ItemType Directory -Path $OutputDirectory -Force)
$registeredTitles = [Collections.Generic.List[string]]::new()
foreach ($taskArch in @('x64', 'x86')) {
    $taskDestination = if ($taskArch -eq 'x64') { $OutputDirectory } else { Join-Path $OutputDirectory 'x86' }
    Copy-TitleRuntime $plans[$taskArch] $taskArch $taskDestination
    foreach ($name in $plans[$taskArch].Registered) { $registeredTitles.Add($name) }
}
$taskFrontend = Join-Path $X64BuildDirectory 'Release\WindowChangerUI.exe'
if (-not (Test-Path -LiteralPath $taskFrontend)) { throw 'Build the x64 Qt Quick frontend before packaging.' }
Copy-Item -LiteralPath $taskFrontend -Destination $OutputDirectory -Force
$taskDeploy = Join-Path $QtRoot 'bin\windeployqt.exe'
$taskQmlScan = @('--qmldir', (Join-Path $PSScriptRoot 'ui'))
$taskSharedAlertDir = Join-Path $X64BuildDirectory 'shared-files-alert'
if (Test-Path -LiteralPath (Join-Path $taskSharedAlertDir 'OperationAlert.qml')) {
    $taskQmlScan += @('--qmldir', $taskSharedAlertDir)
}
$taskQtModules = @()
if (Get-ChildItem -LiteralPath $OutputDirectory -Filter 'MacdowsQtInline64-*.dll' -File) {
    $taskQtModules += '--widgets'
}
& $taskDeploy --release --no-translations --no-opengl-sw --no-compiler-runtime --no-system-dxc-compiler @taskQtModules --skip-plugin-types qmltooling,generic,networkinformation,tls,iconengines,imageformats --verbose 0 @taskQmlScan (Join-Path $OutputDirectory 'WindowChangerUI.exe')
if ($LASTEXITCODE -ne 0) { throw 'Qt runtime deployment failed.' }
Set-Content -LiteralPath (Join-Path $OutputDirectory 'qt.conf') -Encoding ascii -Value "[Paths]`nPrefix=.`nPlugins=.`nQmlImports=qml"
$taskQtLicenseDirectory = Join-Path $OutputDirectory 'licenses\Qt'
[void](New-Item -ItemType Directory -Path $taskQtLicenseDirectory -Force)
$taskQtLicenses = Join-Path $QtRoot 'LICENSES'
if (-not (Test-Path -LiteralPath $taskQtLicenses)) {
    $taskQtLicenses = [IO.Path]::GetFullPath((Join-Path $QtRoot '..\..\Licenses'))
}
Get-ChildItem -LiteralPath $taskQtLicenses -File |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $taskQtLicenseDirectory -Force }
$taskHostDir = Join-Path $OutputDirectory 'host'
[void](New-Item -ItemType Directory -Path $taskHostDir -Force)
# Preserve host-relative includes. All static SDK assets share the archive inventory.
$groups = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'package-host-sources.json') -Raw -Encoding utf8 | ConvertFrom-Json
foreach ($group in $groups.PSObject.Properties) {
    if ($group.Name -notin '.', 'windows-ribbon', 'duilib-title') { throw "Unknown SDK folder: $($group.Name)" }
    $folder = Join-Path $taskHostDir $group.Name
    [void](New-Item -ItemType Directory -Path $folder -Force)
    foreach ($source in $group.Value) {
        if ($source -notmatch '^[\w.-]+(/[\w.-]+)*$' -or $source.Split('/') -contains '..') { throw "Invalid SDK path: $source" }
        $target = Join-Path $folder ([IO.Path]::GetFileName($source))
        if (Test-Path -LiteralPath $target) { throw "Duplicate SDK file: $target" }
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $source) -Destination $target
    }
}
$qtStarter = New-Item -ItemType Directory -Path (Join-Path $X64BuildDirectory 'qt-starter') -Force
$qtProgram = Join-Path $qtStarter.FullName 'QtHost.exe'
& (Join-Path $PSScriptRoot 'Build-QtHost.ps1') -Destination $qtProgram
Copy-Item -LiteralPath $qtProgram -Destination $taskHostDir
foreach ($extension in 'dll', 'lib') {
    Copy-Item -LiteralPath (Join-Path $X64BuildDirectory "Release/WindowCaptionHost64.$extension") -Destination $taskHostDir
    Copy-Item -LiteralPath (Join-Path $X86BuildDirectory "Release/WindowCaptionHost32.$extension") -Destination $taskHostDir
}
# Only include plugin roots for enabled Widgets toolchains. Keep the existing
# MSVC 6.11.1 path stable. Each other ABI gets an isolated generic directory.
$qtHosts = [ordered]@{}
$qtRegistry = Get-Content -LiteralPath (Join-Path $X64BuildDirectory 'Release/adapters.ini')
if (256 -in $plans.x64.Ids) {
    $widgets = ($qtRegistry -join "`n") -split '(?m)^\[Adapter256\]$' | Select-Object -Last 1
    $widgets = (($widgets -split '(?m)^\[Adapter\d+\]$')[0]).Trim() -split "`n"
    if ($widgets -ccontains 'QtVersion=6.11.1') {
        $qtHosts['qt-6.11.1'] = 'Release'
        if ($widgets -cmatch '^QtMinGWFile=') { $qtHosts['qt-6.11.1-mingw'] = 'qt-host/mingw-6.11.1/Release' }
    }
    foreach ($line in ($widgets -cmatch '^QtMsvcVersions=')) {
        foreach ($version in $line.Split('=')[1].Split(',')) {
            if ($version -in '6.4.1','6.8.3','6.10.3') { $qtHosts["qt-$version"] = "qt-host/msvc-$version/Release" }
        }
    }
}
if (284 -in $plans.x64.Ids) { $qtHosts['qt-5.15.2'] = 'qt-host/msvc-5.15.2/Release' }
foreach ($name in $qtHosts.Keys) {
    $mdiPlugins = Join-Path $taskHostDir "$name/generic"
    [void](New-Item -ItemType Directory -Path $mdiPlugins -Force)
    Copy-Item -LiteralPath (Join-Path $X64BuildDirectory "$($qtHosts[$name])/WindowChangerMdi.dll") -Destination $mdiPlugins
}
if ($WithSwing -or $WithSwingWindowPress) {
    $swingArgs = @{}
    if ($WithSwingWindowPress) {
        $swingArgs.WindowPress = $true
        $cache = Join-Path $X64BuildDirectory 'CMakeCache.txt'
        if (Test-Path -LiteralPath $cache) {
            $entry = Select-String -LiteralPath $cache -Pattern '^CMAKE_COMMAND:INTERNAL=(.+)$' | Select-Object -First 1
            if ($entry) { $swingArgs.CMake = $entry.Matches[0].Groups[1].Value }
        }
    }
    & (Join-Path $PSScriptRoot 'swing-title/build.ps1') @swingArgs
    if ($WithSwingWindowPress) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'out/swing-kit/SwingWindowPress64.dll') -Destination $taskHostDir
    }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'out/swing-kit/SwingTitle.jar') -Destination $taskHostDir
}
$taskRuntimeDoc = Get-Content -Raw -Encoding utf8 -LiteralPath (Join-Path $PSScriptRoot 'universal-runtime.md')
$taskCurrentDoc = ($taskRuntimeDoc -split '(?m)^## 构建和测试\s*$', 2)[0].TrimEnd()
Set-Content -LiteralPath (Join-Path $OutputDirectory 'README.md') -Encoding utf8 -Value $taskCurrentDoc
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '..\..\LICENSE.txt') -Destination $OutputDirectory -Force
$taskPrefix = $OutputDirectory.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar
$taskArtifacts = @(Get-ChildItem -LiteralPath $OutputDirectory -File -Recurse | Sort-Object FullName | ForEach-Object {
    [ordered]@{
        path = $_.FullName.Substring($taskPrefix.Length).Replace('\', '/')
        bytes = $_.Length
        sha256 = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    }
})
[ordered]@{
    generatedAtUtc = [DateTime]::UtcNow.ToString('o')
    algorithm = 'SHA256'
    verificationDocument = 'README.md'
    hooks = @($taskArtifacts | Where-Object { $_.path -match '(^|/)MacdowsStyleHook(32|64)-[a-z0-9]+-release\.dll$' } | ForEach-Object { $_.path })
    startupBridges = @($taskArtifacts | Where-Object { $_.path -match '(^|/)MacdowsStartupBridge(32|64)-[a-z0-9]+-release\.dll$' } | ForEach-Object { $_.path })
    originalTitleAdapters = @($registeredTitles | Sort-Object)
    hostIntegrations = @($taskArtifacts | Where-Object { $_.path -like 'host/*' } | ForEach-Object path)
    files = $taskArtifacts
} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $OutputDirectory 'runtime-manifest.json') -Encoding utf8
Write-Output $OutputDirectory
