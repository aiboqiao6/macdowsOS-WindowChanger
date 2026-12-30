param(
    [Parameter(Mandatory)][string]$Release,
    [Parameter(Mandatory)][string]$Ide,
    [switch]$OriginalMenu,
    [switch]$ResourceEditor,
    [switch]$RibbonPreview,
    [switch]$RibbonObjects,
    [switch]$RibbonHandoff,
    [switch]$RibbonAuto,
    [switch]$RibbonMirror,
    [switch]$RibbonCollapse,
    [switch]$RibbonPermissions,
    [switch]$RibbonBelow,
    [switch]$Theme,
    [switch]$Mirror,
    [switch]$Tabs,
    [switch]$TraceTabs,
    [switch]$Document,
    [switch]$DocumentInput,
    [switch]$DocumentMirror,
    [switch]$MainInput,
    [switch]$QueuedTool
)
$ErrorActionPreference='Stop'
$release=(Resolve-Path -LiteralPath $Release).Path
$ide=(Resolve-Path -LiteralPath $Ide).Path
$refresh=$Theme -or $Mirror
if ($TraceTabs) { $Tabs=$true }
if (@(@($Theme,$Mirror,$Tabs,$OriginalMenu,$ResourceEditor,$RibbonPreview,$RibbonObjects,$RibbonHandoff,$RibbonAuto,$RibbonMirror,$RibbonCollapse,$RibbonPermissions,($RibbonBelow -and !$RibbonObjects),$Document,$DocumentInput,$DocumentMirror,$MainInput,$QueuedTool) | Where-Object { $_ }).Count -gt 1) { throw 'Choose one test mode' }
if ($RibbonBelow -and $RibbonHandoff) { throw 'Select automatic or read-only lower Ribbon inspection' }
if ($RibbonHandoff) { $RibbonObjects=$true }
function Read-LayoutLabTheme {
    $result=& "$ide/VsRegEdit.exe" read local WindowChangerLayoutLab HKCU 'ApplicationPrivateSettings\Microsoft\VisualStudio' ColorThemeNew string
    if ($LASTEXITCODE -or $result -notmatch '0\*System\.Guid\*([a-fA-F0-9-]{36})$') { throw 'Cannot identify the test profile theme' }
    return [guid]$Matches[1]
}
$kit=Join-Path (Split-Path (Split-Path $PSScriptRoot)) 'out/vs-title-original-layout-inspection/floating'
$run=New-Item -ItemType Directory -Path (Join-Path $kit ('Installed-'+(Get-Date -Format 'yyyyMMdd-HHmmss')))
$run.FullName
$net=Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319'
$interop=Join-Path $ide 'PublicAssemblies/Microsoft.VisualStudio.Interop.dll'
if (Get-CimInstance Win32_Process -Filter "Name = 'devenv.exe'" | Where-Object { $_.CommandLine -match 'WindowChangerLayoutLab' }) {
    throw 'The dedicated layout test profile is already in use'
}
Push-Location -LiteralPath $run.FullName
try {
    Copy-Item -LiteralPath $interop -Destination .
    & "$net/csc.exe" /nologo /debug:pdbonly /platform:x64 /out:CheckFloating.exe /reference:Accessibility.dll /reference:Microsoft.VisualStudio.Interop.dll "/reference:$net\WPF\UIAutomationClient.dll" "/reference:$net\WPF\UIAutomationTypes.dll" "/reference:$net\WPF\WindowsBase.dll" "$PSScriptRoot\CheckFloating.cs" "$PSScriptRoot\ResourceEditor.cs"
    if ($LASTEXITCODE) { throw 'Build failed' }
    $runner=Join-Path $release 'IsolatedDesktopRunner.exe'
    $mode=if ($OriginalMenu) {'--original-menu'} else {Join-Path $release 'ControllerTestHost.exe'}
    $extra=@()
    if ($ResourceEditor) { $extra=@('--resource-editor') }
    if ($RibbonPreview) { $extra=@('--ribbon-preview') }
    if ($RibbonObjects) { $extra=@('--ribbon-objects') }
    if ($RibbonHandoff) { $extra=@('--ribbon-handoff') }
    if ($RibbonAuto) { $extra=@('--ribbon-auto') }
    if ($RibbonMirror) { $extra=@('--ribbon-mirror') }
    if ($RibbonCollapse) { $extra=@('--ribbon-collapse') }
    if ($RibbonPermissions) { $extra=@('--ribbon-permissions') }
    if ($RibbonBelow) { $extra=@('--ribbon-below') }
    if ($RibbonBelow -and $RibbonObjects) { $extra=@('--ribbon-below-objects') }
    if ($MainInput) { $extra=@('--main-input') }
    if ($MainInput -or $DocumentInput) {
        $bridge=Select-String -LiteralPath "$release/adapters.ini" -Pattern '^File=MacdowsVisualStudioTitle-([0-9a-f]{12})-release\.dll$'
        if (@($bridge).Count -ne 1) { throw 'Expected a single PlatformUI adapter' }
        $version=$bridge.Matches[0].Groups[1].Value
        Get-FileHash -LiteralPath "$release/MacdowsVsTitle-$version.dll","$release/MacdowsVisualStudioTitle-$version-release.dll","$release/ControllerTestHost.exe" |
            Select-Object Path,Hash | ConvertTo-Json | Set-Content 'inputs.json'
    }
    if ($QueuedTool) { $extra=@('--queued-tool') }
    if ($Document) { $extra=@('--document') }
    if ($DocumentInput) { $extra=@('--document-input') }
    if ($Tabs) { $extra=@('--tabs') }
    if ($refresh -or $TraceTabs -or $DocumentMirror -or $RibbonObjects) {
        if ($Theme) { $original=Read-LayoutLabTheme; $extra=@('--theme') }
        elseif ($Mirror) { $extra=@('--mirror') }
        elseif ($DocumentMirror) { $extra=@('--document-mirror') }
        elseif ($TraceTabs) { $extra=@('--trace-tabs') }
        $lab=New-Item -ItemType Directory -Path 'ThemeRuntime'
        $modules=Get-Content (Join-Path (Split-Path $release) 'runtime-Release.txt')
        $managed=@($modules | Where-Object { $_ -match '^MacdowsVsTitle-[a-f0-9]{12}\.dll$' })
        if ($managed.Count -ne 1) { throw 'Cannot identify managed PlatformUI assembly' }
        foreach ($file in $modules + @('ControllerTestHost.exe','WindowStyleHost.exe','WindowInjector.exe','adapters.ini')) {
            if ($file -ne $managed[0]) { Copy-Item -LiteralPath (Join-Path $release $file) -Destination $lab.FullName }
        }
        $name=[IO.Path]::GetFileNameWithoutExtension($managed[0])
        & dotnet build "$PSScriptRoot/ThemeDriver.csproj" -c Release -o $lab.FullName --artifacts-path "$($run.FullName)/build" "-p:AssemblyName=$name" "-p:TestInterop=$interop" -p:NuGetAudit=false *> driver-build.log
        if ($LASTEXITCODE) { Get-Content driver-build.log -Tail 12; throw 'Private theme driver build failed' }
        if ($RibbonObjects) {
            $kit=Join-Path $PSScriptRoot '../../out/mfc-kit/sdk'
            $init=Join-Path $ide '../../VC/Auxiliary/Build/vcvars64.bat'
            $build="call `"$init`" >nul && cl.exe /nologo /EHsc /utf-8 /std:c++17 /MD /LD /D_AFXDLL /D_AFXEXT /DUNICODE /D_UNICODE /DWIN32 /D_WINDOWS /I`"$kit/include`" `"$PSScriptRoot/RibbonObjects.cpp`" /Fe:ThemeRuntime/RibbonObjects.dll /link /LIBPATH:`"$kit/lib/x64`""
            & cmd.exe /d /c $build
            if ($LASTEXITCODE) { throw 'MFC public object query build failed' }
        }
        $mode=Join-Path $lab.FullName 'ControllerTestHost.exe'
    }
    $limit=if ($refresh) { 55000 } else { 130000 }
    try {
        & $runner --inactive --timeout-ms $limit --startup-desktop "$($run.FullName)\CheckFloating.exe" "$ide\devenv.exe" $mode @extra *> desktop.log
        $status=$LASTEXITCODE
    } finally {
        if ($Theme) {
            $saved=Read-LayoutLabTheme
            "original=$original afterExit=$saved" | Set-Content theme.log
            if ($saved -ne $original) {
                # A timed-out lab process cannot run its normal finally block.
                # Repair only our own known transition in the dedicated profile.
                $expected="isolated theme=$original alternate=$saved"
                if (!(Select-String -Path desktop.log -SimpleMatch $expected -Quiet) -or
                    (Get-CimInstance Win32_Process -Filter "Name = 'devenv.exe'" | Where-Object { $_.CommandLine -match 'WindowChangerLayoutLab' })) {
                    throw 'Cannot verify exclusive ownership of the test profile theme'
                }
                & "$ide/VsRegEdit.exe" set local WindowChangerLayoutLab HKCU 'ApplicationPrivateSettings\Microsoft\VisualStudio' ColorThemeNew string "0*System.Guid*$original"
                if ($LASTEXITCODE -or (Read-LayoutLabTheme) -ne $original) { throw 'Test profile theme recovery failed' }
                "recovered=$original" | Add-Content theme.log
                $status=1
            }
        }
    }
    Get-Content desktop.log
    if (Test-Path -LiteralPath 'adapter.log') { Get-Content adapter.log -Tail 14 }
    if (Test-Path 'theme-frames.log') { Get-Content theme-frames.log }
    if ($ResourceEditor -or $RibbonPreview -or $RibbonObjects -or $RibbonAuto -or $RibbonMirror -or $RibbonPermissions -or $RibbonCollapse -or $RibbonBelow) {
        if ($status -or !(Select-String -Path desktop.log -SimpleMatch 'PASS installed resource editor' -Quiet)) {
            throw "Resource editor observation failed ($status)"
        }
        return
    }
    if ($OriginalMenu) {
        if ($status -or !(Select-String -Path desktop.log -SimpleMatch 'PASS original menu baseline' -Quiet)) {
            throw "Original menu baseline failed ($status)"
        }
        return
    }
    if ($refresh) {
        $action=if ($Theme) { 'theme' } else { 'mirror' }
        if ($status -or !(Select-String -Path desktop.log -SimpleMatch "PASS floating $action round trip" -Quiet)) {
            throw "Floating $action check failed ($status)"
        }
    }
    if ($DocumentMirror) {
        if ($status -or !(Select-String -Path desktop.log -SimpleMatch 'PASS installed document mirror and original controls' -Quiet)) {
            throw "Document mirror check failed ($status)"
        }
        $frames=@(Get-Content theme-frames.log | Where-Object { $_ -match '^frame ' })
        if ($frames.Count -ne 4 -or ($frames -notmatch 'ready=True$')) { throw 'Missing a document direction state' }
        return
    }
    if ($MainInput) {
        if ($status -or !(Select-String -Path desktop.log -SimpleMatch 'PASS installed main title and restored commands' -Quiet)) {
            throw "Main input check failed ($status)"
        }
        return
    }
    if ($DocumentInput) {
        if ($status -or !(Select-String -Path desktop.log -SimpleMatch 'PASS installed document native hits and minimize' -Quiet)) {
            throw "Document input check failed ($status)"
        }
        return
    }
    if ($Document) {
        if ($status -or !(Select-String -Path desktop.log -SimpleMatch 'PASS installed document title and detach' -Quiet)) {
            throw "Document window check failed ($status)"
        }
        $frames = @(Get-Content adapter.log | Where-Object { $_ -match '^Floating .* first rendering ' })
        if ($frames.Count -ne 2 -or ($frames -notmatch 'first rendering (ShellTitle|GroupTitle) ready=True$')) {
            throw 'Expected both document title first renders'
        }
        return
    }
    if ($TraceTabs) {
        $frames=Get-Content theme-frames.log
        if (($frames -match '^FAIL |ready=False') -or !($frames -match '^frame .* TabGroupControl .*ready=True') -or
            !($frames -match '^frame .* ViewFrame .*ready=True')) { throw 'Missing successful single and grouped header renders' }
    }
    if (!$status) {
        $renders=@(Get-Content adapter.log | Where-Object { $_ -match '^Floating \d+ first rendering ' })
        $tools=@(Get-Content desktop.log | ForEach-Object {
            if ($_ -match 'WPF hwnd=(\d+) owner=[1-9]\d* adapter=282 timing=1 ') { $Matches[1] }
        })
        if ($refresh) {
            if ($tools.Count -ne 3 -or @($tools | Select-Object -Unique).Count -ne 1) { throw 'Floating window changed during refresh' }
            $tools=@($tools[0])
        } elseif ($QueuedTool) {
            if ($tools.Count -ne 1 -or !(Select-String -Path desktop.log -SimpleMatch 'PASS native tool commands restored with main title still mounted' -Quiet)) {
                throw 'Expected independent tool release with main title still mounted'
            }
        } elseif ($Tabs) {
            if ($tools.Count -ne 2 -or !(Select-String -Path desktop.log -SimpleMatch 'PASS installed tab group selection and hide' -Quiet)) {
                throw 'Expected selected tool to hide in a real group'
            }
            $tools=@($tools|Select-Object -Unique)
        } elseif ($tools.Count -ne 3) { throw 'Expected a float, a reopen and a refloat after docking' }
        foreach ($handle in $tools) {
            if (!($renders -match "^Floating $handle first rendering \w+ ready=True$")) {
                throw "No successful first render for floating HWND $handle"
            }
        }
    }
    if ($status -or !(Select-String -Path desktop.log -SimpleMatch 'PASS redock original tool after detach' -Quiet)) {
        throw "Installed IDE verification failed ($status)"
    }
} finally { Pop-Location }
