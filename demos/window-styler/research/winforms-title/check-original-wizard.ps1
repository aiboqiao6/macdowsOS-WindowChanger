param([string]$Build='../../out/title-layout-current-x64')
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/../.."
try {
    $bin=(Resolve-Path "$Build/Release").Path
    $hash=(Get-Content out/portable-roles1/forms.json -Raw|ConvertFrom-Json).matched[0].sha256
    $bundle=(Get-Content out/portable-roles1/roles.json -Raw|ConvertFrom-Json).groups.$hash.paths[0]
    $work=(New-Item -Type Directory -Path ("out/forms-original-"+(Get-Date -Format 'yyyyMMdd-HHmmssfff'))).FullName
    $work
    dotnet build "$PSScriptRoot/OriginalWizard.csproj" -c Release -o "$work/bin" "-p:BaseIntermediateOutputPath=$work/obj/" *> "$work/build.log"
    if($LASTEXITCODE){Get-Content "$work/build.log" -Tail 10;throw 'Build failed'}
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 20000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --observe-ms 3500 --restoration-snapshots --require-pre-show wizard "$work/bin/OriginalWizard.exe" ('"'+$bundle+'"') *> "$work/desktop.log"
    $rc=$LASTEXITCODE
    $lines=Get-Content "$work/bin/original.log"
    $lines | Where-Object {$_ -notmatch '^\d+ '} | Select-Object -First 15
    $trace=Get-Content "$work/desktop.log" -Raw
    if($rc -or $trace -notmatch 'timing=1 fixtureFirstPaint=2 .*adapter=301 .*moduleOriginVerified=1' -or
       $trace -notmatch 'dialog-show; .*origin=1 ready=1' -or $trace -notmatch 'exitedAfterClose=1' -or @($lines -match '^PASS ').Count -ne 7 -or $lines -match '^FAIL '){throw 'Original wizard failed'}
} finally { Pop-Location }
