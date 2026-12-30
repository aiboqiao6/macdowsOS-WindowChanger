param([string]$Build='../../out/title-layout-current-x64',
      [string]$Container='C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/UserControlTestContainer.exe')
$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $bin=(Resolve-Path "$Build/Release").Path
    $exe=(Resolve-Path -LiteralPath $Container).Path
    if (Get-Process -Name ([IO.Path]::GetFileNameWithoutExtension($exe)) -ErrorAction SilentlyContinue) { throw 'Container already open' }
    $work=(New-Item -ItemType Directory -Path ("out/forms-preview-"+(Get-Date -Format 'yyyyMMdd-HHmmssfff'))).FullName
    $work
    $assembly="$work\Previews.dll"
    & "$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo /target:library /reference:System.Windows.Forms.dll /reference:System.Drawing.dll "/out:$assembly" "$PSScriptRoot\PreviewChecks.cs"
    if ($LASTEXITCODE) {throw 'Fixture compile error'}
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 20000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --sample-profile "$work/profile" --observe-ms 2300 --restoration-snapshots --layout-buttons "$work/layout" Preview $exe ('"'+$assembly+'"') *> "$work/desktop.log"
    $rc=$LASTEXITCODE
    Select-String "$work/desktop.log" -Pattern 'eligible=1|system-menu-layout|restored=|exitedAfterClose|failures=|child-exit='
    $checks=Get-Content "$work/profile/preview.log"
    $checks
    if ($rc -or @($checks -match '^PASS ').Count -ne 6 -or $checks -match '^FAIL ') { throw 'Preview failed' }
} finally {Pop-Location}

