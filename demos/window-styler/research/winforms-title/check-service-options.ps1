param([string]$Build='out/title-layout-wpf-Win32',
      [string]$Package,
      [switch]$ServicePrompt,
      [string]$Editor='C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\WcfTestClient.exe')
$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $exe=(Resolve-Path -LiteralPath $Editor).Path
    if ((Get-FileHash -LiteralPath $exe).Hash -ne '9C099F9F7767D4C43C552D06C05984E432815A2E4FE47EBBA59768C8AEBA1146' -or
        [IO.Path]::GetFileName($exe) -ne 'WcfTestClient.exe') { throw 'Unexpected fixture' }
    $bin=(Resolve-Path "$Build/Release").Path
    $dir=(New-Item -ItemType Directory -Path ("out/forms-wcf-"+(Get-Date -Format 'yyyyMMdd-HHmmssfff'))).FullName
    Write-Output $dir
    $fx="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319"
    $refs=foreach($a in 'UIAutomationClient','UIAutomationTypes','WindowsBase') {"/reference:$fx/WPF/$a.dll"}
    $extra=@()
    if($ServicePrompt){$extra+='/define:SERVICE_PROMPT'}
    & "$fx/csc.exe" /nologo /platform:x86 /optimize+ /define:CONFIG_EDITOR /define:SERVICE_OPTIONS @extra /reference:Accessibility.dll @refs "/out:$dir\CheckDocument.exe" "$PSScriptRoot\CheckDocument.cs" "$PSScriptRoot\CheckConfig.cs"
    if($LASTEXITCODE){throw 'Driver build failed'}
    $controller="$bin/ControllerTestHost.exe"
    if($Package) {
        $stage=Join-Path $dir 'runtime'
        Expand-Archive -LiteralPath $Package -DestinationPath $stage
        if(!(Test-Path -LiteralPath "$stage/x86/WindowStyleHost.exe") -or
            (Get-FileHash "$stage/WindowStyleHost.exe").Hash -ne (Get-FileHash "$bin/WindowStyleHost.exe").Hash) {
            throw 'Expected a matching universal package and x64 test build'
        }
        Copy-Item -LiteralPath $controller -Destination $stage
        $controller="$stage/ControllerTestHost.exe"
        Get-FileHash -LiteralPath $Package | Select-Object Path,Hash | ConvertTo-Json | Set-Content "$dir/package.json"
    }
    # Only create fresh test directories. Never open a pre-existing service list.
    $docs=[Environment]::GetFolderPath('MyDocuments')
    $temp=Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'Temp'
    $roots=@((Join-Path $docs 'Test Client Projects'),(Join-Path $temp 'Test Client Projects'))
    foreach($root in $roots) {
        if((Test-Path -LiteralPath $root) -or !(Test-Path -LiteralPath (Split-Path $root) -PathType Container)) {throw 'Fresh profile required'}
    }
    $created=@()
    $stream=$null
    try {
        foreach($root in $roots){
            $created+=(New-Item -ItemType Directory -Path $root).FullName
            $created+=(New-Item -ItemType Directory -Path (Join-Path $root '17.0')).FullName
        }
        $option=Join-Path $created[1] 'WcfTestClient.exe.option'
        [IO.File]::Open($option,'CreateNew','Write','None').Dispose()
        $stream=[IO.File]::Open($option,'Open','Read','Read')
        & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 24000 --startup-desktop "$dir\CheckDocument.exe" $exe "$dir/blank" $controller *> "$dir/desktop.log"
        $code=$LASTEXITCODE
        Get-Content "$dir/desktop.log"
        if($code){throw "Driver exit $code"}
    } finally {
        if($stream) {
            $stream.Dispose()
            if((Get-Item -LiteralPath $option).Length -eq 0){Remove-Item -LiteralPath $option}
        }
        # Directory.Delete without recursion refuses any non-empty path.
        [array]::Reverse($created)
        foreach($folder in $created){[IO.Directory]::Delete($folder,$false)}
    }
} finally {Pop-Location}

