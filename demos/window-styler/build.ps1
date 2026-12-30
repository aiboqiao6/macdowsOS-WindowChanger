param(
    [ValidateSet('x64', 'Win32')][string]$Architecture = 'x64',
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [ValidateSet('Build', 'Rebuild', 'Clean')][string]$Action = 'Build',
    [string]$BuildDirectory,
    [switch]$GenerateOnly,
    [switch]$Run,
    [switch]$WithX86,
    [switch]$Test,
    [string]$QtRoot,
    [string]$MfcSdk,
    [string]$QtMinGWRoot,
    [string[]]$QtMsvcKits,
    [string]$MinGWBin,
    [switch]$WpfSamples,
    [switch]$WpfTitleLayout = $true,
    [switch]$WinFormsTitleLayout = $true,
    [string]$UltraToolbarsDirectory = '',
    [switch]$AvaloniaTitleLayout = $true,
    [switch]$WinUI3TitleLayout = $true,
    [switch]$FrameworkResearch
)
$ErrorActionPreference = 'Stop'
$demoRoot = $PSScriptRoot
. (Join-Path $demoRoot 'development-tools.ps1')
$cmakePath = Get-DevelopmentTool 'cmake'
if (-not $BuildDirectory) { $BuildDirectory = Join-Path $demoRoot "out\vs-$Architecture" }
# Set-Location can differ from the process working directory in a caller.
# Resolve even a new build tree relative to PowerShell's filesystem location.
$buildDirectory = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BuildDirectory)
$x64 = $Architecture -eq 'x64'
$includePeer = $x64 -and ($WithX86 -or $Run)
if ($includePeer) {
    $peerDirectory = Join-Path $demoRoot 'out\vs-Win32'
    if ($buildDirectory.TrimEnd([char[]]'\/') -ieq $peerDirectory) {
        throw 'The two architectures need separate build trees.'
    }
    $peerOutput = Join-Path $buildDirectory "$Configuration\x86"
    . (Join-Path $demoRoot 'package-title-registry.ps1')
}
if ($Action -eq 'Clean') {
    if (Test-Path -LiteralPath (Join-Path $buildDirectory 'CMakeCache.txt')) {
        & $cmakePath --build $buildDirectory --config $Configuration --target clean
        if ($LASTEXITCODE -ne 0) { throw 'Clean failed.' }
    }
    if ($includePeer) { Remove-TitleRuntimeCopies $peerOutput }
    return
}
$research = $FrameworkResearch.IsPresent
if ($x64 -and $Configuration -eq 'Release' -and !$PSBoundParameters.ContainsKey('QtMinGWRoot')) {
    $kit = if ($QtRoot) { $QtRoot } else { 'C:/Qt/6.11.1/msvc2022_64' }
    $gnu = Join-Path (Split-Path $kit) 'mingw_64'
    $compiler = if ($MinGWBin) { $MinGWBin } else { 'C:/Qt/Tools/mingw1310_64/bin' }
    if ((Test-Path "$gnu/lib/cmake/Qt6/Qt6Config.cmake") -and (Test-Path "$compiler/g++.exe")) {
        $QtMinGWRoot = $gnu
    }
}
# Retain explicit overrides and use available SDKs on development machines.
if (!$PSBoundParameters.ContainsKey('MfcSdk') -and (Test-Path "$demoRoot/out/mfc-kit/sdk/include/afxext.h")) {
    $MfcSdk = "$demoRoot/out/mfc-kit/sdk"
}
if (!$PSBoundParameters.ContainsKey('UltraToolbarsDirectory') -and $WinFormsTitleLayout) {
    $officeRoot = if ($env:ProgramW6432) { $env:ProgramW6432 } else { $env:ProgramFiles }
    $dcf = "$officeRoot/Microsoft Office/root/vfs/ProgramFilesX86/Microsoft Office/Office16/DCF"
    if ((Test-Path "$dcf/Infragistics2.Shared.v11.1.dll") -and
        (Test-Path "$dcf/Infragistics2.Win.v11.1.dll") -and
        (Test-Path "$dcf/Infragistics2.Win.UltraWinToolbars.v11.1.dll")) {
        $UltraToolbarsDirectory = $dcf
    }
}
if ($x64 -and $Configuration -eq 'Release' -and !$PSBoundParameters.ContainsKey('QtMsvcKits')) {
    $sdk = "$demoRoot/out/qt-title-kits/sdk"
    $QtMsvcKits = @("$sdk/6.4.1/msvc2019_64", "$sdk/6.8.3/msvc2022_64", $sdk, "$sdk/5.15.2/msvc2019_64") | Where-Object {
        (Test-Path "$_/lib/cmake/Qt6/Qt6Config.cmake") -or (Test-Path "$_/lib/cmake/Qt5/Qt5Config.cmake")
    }
}
$configureOptions = @(
    "-DSTYLER_FRAMEWORK_RESEARCH=$([int]$research)",
    "-DSTYLER_QT_SAMPLES=$([int]($research -and $x64))",
    "-DSTYLER_WPF_SAMPLES=$([int]$WpfSamples.IsPresent)",
    "-DSTYLER_QT_ADAPTER=$([int]$x64)",
    "-DSTYLER_WINFORMS_ADAPTER=$([int]($WinFormsTitleLayout.IsPresent -or $UltraToolbarsDirectory))",
    "-DSTYLER_ULTRA_TOOLBARS_DIR=$UltraToolbarsDirectory",
    "-DSTYLER_WPF_ADAPTER=$([int]($research -or $WpfTitleLayout))"
)
$configureOptions += "-DSTYLER_WINUI3_EXPERIMENT=$([int]($x64 -and ($research -or $WinUI3TitleLayout)))"
$configureOptions += "-DSTYLER_AVALONIA_INLINE=$([int]($x64 -and ($research -or $AvaloniaTitleLayout)))"
if ($MfcSdk) { $configureOptions += "-DSTYLER_MFC_SDK:PATH=$MfcSdk" }
if ($QtRoot) { $configureOptions += "-DCMAKE_PREFIX_PATH=$QtRoot" }
$configureOptions += "-DSTYLER_QT_MINGW_ROOT=$QtMinGWRoot"
$kitPaths = @($QtMsvcKits | Where-Object { $_ } | ForEach-Object {
    (Resolve-Path -LiteralPath $_).Path.Replace('\', '/')
})
$configureOptions += "-DSTYLER_QT_MSVC_KITS=$($kitPaths -join ';')"
if ($MinGWBin) { $configureOptions += "-DSTYLER_MINGW_BIN=$MinGWBin" }
if ($x64 -and ($research -or $WinUI3TitleLayout) -and
    -not (Test-Path -LiteralPath (Join-Path $demoRoot 'out/winui3-sdk/winrt/Microsoft.UI.Xaml.h'))) {
    & (Join-Path $demoRoot 'prepare-winui3-sdk.ps1')
}
& $cmakePath -S $demoRoot -B $buildDirectory -G 'Visual Studio 17 2022' -A $Architecture @configureOptions
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
Write-Output "Visual Studio solution: $(Join-Path $buildDirectory 'MacdowsWindowStyler.sln')"
if ($GenerateOnly) { return }
$buildOptions = @('--build', $buildDirectory, '--config', $Configuration, '--parallel', '4')
if ($Action -eq 'Rebuild') { $buildOptions += '--clean-first' }
& $cmakePath @buildOptions
if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
if ($QtRoot -and $FrameworkResearch -and $Architecture -eq 'x64') {
    # Deploy only for the ordinary sample process. The hook loads this runtime
    # plugin only after confirming matching Qt libraries are already in target.
    $qtConfiguration = '--' + $Configuration.ToLowerInvariant()
    & (Join-Path $QtRoot 'bin\windeployqt.exe') $qtConfiguration --no-translations --no-compiler-runtime --no-opengl-sw (Join-Path $buildDirectory "$Configuration\QtInlineTargets.exe")
    if ($LASTEXITCODE -ne 0) { throw 'Qt sample runtime deployment failed.' }
}
if ($includePeer) {
    # Build under the same configuration. Do not recurse into -Run or -Test,
    # or inherit x64-only Qt, WinUI and Avalonia switches.
    $peerOptions = @{
        Architecture = 'Win32'
        Configuration = $Configuration
        Action = $Action
        BuildDirectory = $peerDirectory
        WpfTitleLayout = $WpfTitleLayout
        WinFormsTitleLayout = $WinFormsTitleLayout
        UltraToolbarsDirectory = $UltraToolbarsDirectory
    }
    if ($MfcSdk) { $peerOptions.MfcSdk = $MfcSdk }
    & (Join-Path $demoRoot 'build.ps1') @peerOptions
    $peerPlan = Get-TitleRuntimePlan $peerDirectory x86 $Configuration
    Copy-TitleRuntime $peerPlan x86 $peerOutput -Incremental
    Write-Output "Win32 runtime: $peerOutput ($($peerPlan.Ids.Count) adapters)"
}
if ($Test) {
    $originalPath = $env:PATH
    if ($QtRoot) { $env:PATH = (Join-Path $QtRoot 'bin') + ';' + $env:PATH }
    try {
        & (Join-Path (Split-Path $cmakePath) 'ctest.exe') --test-dir $buildDirectory -C $Configuration --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw 'Integration tests failed.' }
    } finally { $env:PATH = $originalPath }
}
if ($Run) { Start-Process -FilePath (Join-Path $buildDirectory "$Configuration\WindowStyler.exe") -Verb RunAs }
