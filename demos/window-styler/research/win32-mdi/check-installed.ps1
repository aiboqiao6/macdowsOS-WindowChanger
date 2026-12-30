[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Build,
    [Parameter(Mandatory)][string]$Package,
    [ValidateSet('Menus','Actions','Stock','Trace','Runtime','Startup','Switch','Grid','Workspace','Empty','Popups','Position','Refresh','Initial')][string]$Mode='Menus'
)
$ErrorActionPreference='Stop'
$demo=Split-Path (Split-Path $PSScriptRoot)
$workspace=Split-Path (Split-Path $demo)
$build=(Resolve-Path -LiteralPath $Build).Path
$package=(Resolve-Path -LiteralPath $Package).Path
$release=Join-Path $build Release
$runner=Join-Path $release IsolatedDesktopRunner.exe
$python=(Get-Command python.exe -CommandType Application | Select-Object -First 1).Source
$driver=Join-Path $PSScriptRoot observe-document.py
$label=Get-Date -Format 'MMddHHmmssfff'
$dest=Join-Path $workspace "out/mdi-$label"
if ((Join-Path $dest data).Length -ge 75) { throw 'A short local output path is required by the text driver' }
if (Get-Process MSQRY32 -ErrorAction SilentlyContinue) { throw 'An existing query process is running' }
$null=New-Item -ItemType Directory -Path $dest
Write-Output $dest
$arguments=@('-B',$driver,$dest)
if ($Mode -eq 'Stock') {
    $arguments+='--stock-actions'
} elseif ($Mode -in 'Runtime','Startup','Switch','Grid','Workspace','Empty','Popups','Position','Refresh','Initial') {
    # Keep the package's production registry intact. Use the same scoped
    # controller driver without the experimental trace or observation DLL.
    $manifest=Get-Content -LiteralPath "$package/runtime-manifest.json" -Raw | ConvertFrom-Json
    $runtime=(New-Item -ItemType Directory -Path "$dest/private").FullName
    $prefix=''; $bits=64; $width=8
    if ((Get-Content "$build/runtime-Release.txt" -First 1) -like 'MacdowsStyleHook32-*') {
        if ($Mode -ne 'Initial') { throw 'Installed query requires a 64-bit build' }
        $prefix='x86/'; $bits=32; $width=4
    }
    $files=@("${prefix}WindowStyleHost.exe","${prefix}adapters.ini") +
        @($manifest.hooks | Where-Object { $_ -like "${prefix}MacdowsStyleHook$bits-*.dll" }) +
        @($manifest.startupBridges | Where-Object { $_ -like "${prefix}MacdowsStartupBridge$bits-*.dll" }) +
        @($manifest.originalTitleAdapters | Where-Object {
            $_ -like "${prefix}MacdowsMdiInline-$width-*.dll" -or $_ -like "${prefix}MacdowsMenuInline-$width-*.dll"
        })
    if ($files.Count -ne 6) { throw 'Missing production MDI runtime' }
    $files+=@($manifest.files.path | Where-Object { $_ -like "${prefix}MacdowsMfcMdi-$width-*.dll" })
    foreach ($name in $files) {
        if (($prefix + [IO.Path]::GetFileName($name)) -ne $name) { throw 'Unexpected runtime path' }
        $entry=@($manifest.files | Where-Object { $_.path -eq $name })
        if ($entry.Count -ne 1 -or (Get-FileHash -LiteralPath "$package/$name").Hash -ne $entry[0].sha256) {
            throw "Unexpected runtime digest for $name"
        }
        Copy-Item -LiteralPath "$package/$name" -Destination $runtime
    }
    Copy-Item -LiteralPath "$release/ControllerTestHost.exe" -Destination $runtime
    if ($Mode -eq 'Initial') {
        Copy-Item -LiteralPath "$release/Win32MdiRuntimeTests.exe" -Destination $runtime
    }
    $arguments+=@(@{Initial='--initial-merge';Runtime='--runtime-actions';Startup='--startup-menu';Switch='--switch-menu';Grid='--grid-menu';Workspace='--workspace-menu';Empty='--empty-menu';Popups='--popup-menu';Position='--position-menu';Refresh='--refresh-menu'}[$Mode],$runtime)
} else {
    $source=Join-Path $demo win32-mdi-title.h
    $export=Join-Path $package host/win32-mdi-title.h
    if ((Get-FileHash -LiteralPath $source).Hash -ne (Get-FileHash -LiteralPath $export).Hash) {
        throw 'Source and package MDI sessions do not match'
    }
    $manifest=Get-Content -LiteralPath "$package/runtime-manifest.json" -Raw | ConvertFrom-Json
    $cmake=(Select-String -LiteralPath "$build/CMakeCache.txt" -Pattern '^CMAKE_COMMAND:INTERNAL=').Line.Split('=')[1]
    & $cmake -S $PSScriptRoot -B "$dest/build" -G 'Visual Studio 17 2022' -A x64 *> "$dest/config.log"
    if ($LASTEXITCODE) { throw 'Observer configuration failed' }
    & $cmake --build "$dest/build" --config Release --target MdiMenuObservation --parallel 2 *> "$dest/build.log"
    if ($LASTEXITCODE) { throw 'Observer build failed' }
    $runtime=(New-Item -ItemType Directory -Path "$dest/private").FullName
    $files=@('WindowStyleHost.exe') + @($manifest.hooks | Where-Object { $_ -like 'MacdowsStyleHook64-*.dll' }) +
        @($manifest.startupBridges | Where-Object { $_ -like 'MacdowsStartupBridge64-*.dll' })
    if ($files.Count -ne 3) { throw 'Missing x64 runtime' }
    foreach ($name in $files) {
        if ([IO.Path]::GetFileName($name) -ne $name) { throw 'Unexpected runtime path' }
        $entry=@($manifest.files | Where-Object { $_.path -eq $name })
        if ($entry.Count -ne 1 -or (Get-FileHash -LiteralPath "$package/$name").Hash -ne $entry[0].sha256) {
            throw "Unexpected runtime digest for $name"
        }
        Copy-Item -LiteralPath "$package/$name" -Destination $runtime
    }
    Copy-Item -LiteralPath "$release/ControllerTestHost.exe","$dest/build/Release/MdiMenuObservation.dll" -Destination $runtime
    Copy-Item -LiteralPath "$PSScriptRoot/observer.ini" -Destination "$runtime/adapters.ini"
    Get-ChildItem -LiteralPath $runtime -File | Get-FileHash | Select-Object Path,Hash |
        ConvertTo-Json | Set-Content "$dest/runtime.json" -Encoding utf8
    $arguments+=@(@{Menus='--compare-menus';Actions='--document-actions';Trace='--trace-close'}[$Mode],$runtime)
}
if (Get-Process MSQRY32 -ErrorAction SilentlyContinue) { throw 'An existing query process is running' }
& $runner --inactive --timeout-ms 39000 --startup-desktop $python @arguments *> "$dest/process.log"
if ($LASTEXITCODE -or !(Select-String -LiteralPath "$dest/process.log" -SimpleMatch 'child-exit=0; timed-out=0; inactive=1' -Quiet)) {
    throw "MDI comparison did not complete on the isolated desktop. See $dest/process.log"
}
Get-Content -LiteralPath "$dest/popups.jsonl" -Tail 1
