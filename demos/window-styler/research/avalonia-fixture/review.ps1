param(
    [Parameter(Mandatory)][string]$Build,
    [string]$DotNet = 'dotnet',
    [switch]$Stock,
    [switch]$Interrupt,
    [switch]$Pending,
    [switch]$NavSkin,
    [switch]$Edges,
    [switch]$Vacant,
    [switch]$Controller
)
$ErrorActionPreference = 'Stop'
if ($Stock -and ($Controller -or $Interrupt -or $Pending -or $NavSkin -or $Edges -or $Vacant)) { throw 'Select the stock review alone.' }
if ($Interrupt -and ($NavSkin -or $Vacant -or $Edges -or $Pending)) { throw 'Select the interruption review alone.' }
if ($NavSkin -and ($Vacant -or $Edges -or $Pending)) { throw 'Select the navigation skin review alone.' }
if (($Vacant -and $Edges) -or ($Pending -and ($Vacant -or $Edges))) { throw 'Select one managed review.' }
$build = (Resolve-Path -LiteralPath $Build).Path
$bin = Join-Path $build 'Release'
$dot = (Get-Command $DotNet -CommandType Application).Source
$library = @(Get-Content "$build/runtime-Release.txt" | Where-Object { $_ -match '^MacdowsAvaloniaTree-[a-f0-9]+\.dll$' })
if ($library.Count -ne 1) { throw 'Select a build with one Avalonia title adapter.' }
$tree = (Resolve-Path -LiteralPath (Join-Path $bin $library[0])).Path
$tag = $library[0].Split('-')[1].Split('.')[0]
$out = Join-Path $build ("avalonia-watch/$tag-" + (Get-Date -Format 'yyyyMMdd-HHmmssfff'))
$null = New-Item -ItemType Directory -Path $out
Write-Output $out
& $dot build "$PSScriptRoot/Fixture.csproj" -c Release -o "$out/fixture" *> "$out/build.log"
if ($LASTEXITCODE) { Get-Content "$out/build.log" -Tail 12; throw 'Build failed' }
if ($Controller) {
    if ($Edges) { throw "Use -Edges for the managed review only." }
    $oldRoot = $env:DOTNET_ROOT_X64
    $oldVacant = $env:WC_AVALONIA_VACANT
    $oldPending = $env:WC_AVALONIA_PENDING
    $oldInterrupt = $env:WC_AVALONIA_INTERRUPT
    $oldSkin = $env:WC_AVALONIA_NAVSKIN
    try {
        $env:WC_AVALONIA_VACANT = [int]$Vacant.IsPresent
        $env:WC_AVALONIA_PENDING = [int]$Pending.IsPresent
        $env:WC_AVALONIA_INTERRUPT = [int]$Interrupt.IsPresent
        $env:WC_AVALONIA_NAVSKIN = [int]$NavSkin.IsPresent
        $env:DOTNET_ROOT_X64 = Split-Path $dot
        & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 35000 --startup-desktop "$bin/ControllerQtTests.exe" "$bin/ControllerQtTestHost.exe" --avalonia-title "$out/fixture/Fixture.exe" $out *> "$out/desktop.log"
        $result = $LASTEXITCODE
    } finally {
        $env:DOTNET_ROOT_X64 = $oldRoot
        $env:WC_AVALONIA_VACANT = $oldVacant
        $env:WC_AVALONIA_PENDING = $oldPending
        $env:WC_AVALONIA_INTERRUPT = $oldInterrupt
        $env:WC_AVALONIA_NAVSKIN = $oldSkin
    }
    Get-Content "$out/desktop.log" -Tail 4
    if (Test-Path "$out/layout.log") { Get-Content "$out/layout.log" }
    if ($Pending -and !(Select-String -Quiet -Path "$out/layout.log" -Pattern "^same maximized visible frame, title and body=True$")) { throw 'Missing maximized frame comparison' }
    if ($Pending -and !(Select-String -Quiet -Path "$out/layout.log" -Pattern "^focus swap recovered=True")) { throw 'Missing focus review' }
    if ($Pending -and !(Select-String -Quiet -Path "$out/layout.log" -Pattern "^cached definition first release=True recover=True editor=True detaches=0$")) { throw 'Missing no-input definition handoff' }
    if ($Pending -and !(Select-String -Quiet -Path "$out/layout.log" -Pattern "^row release=True expand=True intact=True actions=1 stale=0 detaches=0$")) { throw 'Missing title row handoff' }
    if ($Vacant -and !(Select-String -Quiet -Path "$out/layout.log" -Pattern "^vacant first cell=True")) { throw 'Missing vacant title review' }
    if ($NavSkin -and !(Select-String -Quiet -Path "$out/layout.log" -Pattern "^navigation skin restored=True")) { throw 'Missing controller skin review' }
    if ($Interrupt -and !(Select-String -Quiet -Path "$out/layout.log" -Pattern "^modal handoff=True ")) { throw 'Missing modal controller review' }
    if ($result) { throw "Controller title review failed ($result)" }
    return
}
$extra = @()
if ($Stock) { $extra += '--fixture-stock' }
if ($Interrupt) { $extra += '--fixture-interrupt' }
if ($NavSkin) { $extra += '--fixture-nav-skin' }
if ($Vacant) { $extra += '--fixture-vacant' }
if ($Pending) { $extra += '--fixture-pending' }
if ($Edges) { $extra += '--fixture-edges' }
& "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 18000 --startup-desktop $dot exec "$out/fixture/Fixture.dll" "--fixture-output=$out" "--fixture-review=$tree" @extra *> "$out/desktop.log"
$code = $LASTEXITCODE
Get-Content "$out/desktop.log" -Tail 3
if (Test-Path "$out/review.log") { Get-Content "$out/review.log" }
if ($Stock -and !(Select-String -Quiet -Path "$out/review.log" -Pattern "^PASS skin reinserted once")) { throw 'Missing stock title review' }
if ($Interrupt -and !(Select-String -Quiet -Path "$out/review.log" -Pattern "^interrupt ")) { throw 'Missing interruption review' }
if ($NavSkin -and !(Select-String -Quiet -Path "$out/review.log" -Pattern "^navigation skin ")) { throw 'Missing navigation skin review' }
if ($Pending -and !(Select-String -Quiet -Path "$out/review.log" -Pattern "^same-size column ")) { throw 'Missing pending review' }
if ($Pending -and !(Select-String -Quiet -Path "$out/review.log" -Pattern "^PASS later layout cannot reclaim detached titles$")) { throw 'Missing batch release review' }
if ($Edges -and !(Select-String -Quiet -Path "$out/review.log" -Pattern "^template change ")) { throw 'Missing edge review' }
if ($code -or !(Test-Path "$out/review.log") -or (Select-String -Quiet -Path "$out/review.log" -Pattern "^FAIL ")) { throw "Title review failed ($code)" }
