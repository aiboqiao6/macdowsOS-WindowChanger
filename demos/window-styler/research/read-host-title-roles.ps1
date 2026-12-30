param([Parameter(Mandatory)][string]$Dumpbin,[Parameter(Mandatory)][string]$Output,
      [string]$Inventory='out/framework-inventory-20261212/shared-hosts')
$ErrorActionPreference='Stop'
$helpers=(Get-Content "$Inventory/entry-display-helper.json" -Raw | ConvertFrom-Json).groups.psobject.Properties
$apps=(Get-Content "$Inventory/native-roles.json" -Raw | ConvertFrom-Json).assigned | Where-Object role -match 'React Native|WinRT'
function Read-HostRole([string]$path,[string]$expected) {
    $hash=(Get-FileHash -LiteralPath $path).Hash
    if($expected -and $hash -ne $expected){throw "Inventory changed: $path"}
    $imports=& $Dumpbin /imports $path
    if($LASTEXITCODE){throw "Unreadable imports: $path"}
    $bytes=[IO.File]::ReadAllBytes($path)
    $tokens='(?i)\b(?:Windows\.UI\.Xaml\.(?:Window|Application|Controls\.Canvas)|WEX\.TestExecution\.TailoredApplicationView(?:Factory)?|CreateWindowEx[AW]|DialogBoxParam[AW]|MessageBox[AW]|SetTitleBar|CoreApplicationViewTitleBar|ApplicationViewTitleBar|ExtendsContentIntoTitleBar|user32\.dll)\b'
    $markers=foreach($s in [Text.Encoding]::ASCII.GetString($bytes),[Text.Encoding]::Unicode.GetString($bytes),[Text.Encoding]::Unicode.GetString($bytes,1,$bytes.Length-1)){
        [regex]::Matches($s,$tokens) | ForEach-Object Value
    }
    [pscustomobject]@{
        path=$path; sha256=$hash
        libraries=@($imports | Where-Object {$_ -match '^    [^ ]+\.dll$'} | ForEach-Object Trim | Sort-Object -Unique)
        symbols=@($imports | ForEach-Object {
            if($_ -match '\s\??(HostApplicationRun\w+|CreateReactInstance|loadScriptFromString|CreateWindow\w+|RegisterClass\w*|GetMessageW|DispatchMessageW|MessageBox\w*|DialogBox\w*|SHGetFolderPathW|CommandLineToArgvW|RegisterWindowMessage\w*)\b'){$Matches[1]}
        } | Sort-Object -Unique)
        markers=@($markers | Sort-Object -Unique)
    }
}
$roles=foreach($h in $helpers){
    Read-HostRole $h.Value.paths[0] $h.Name
}
$hosts=foreach($app in $apps){
    Read-HostRole $app.paths[0] $app.sha256
    if($app.role -match 'WinRT'){Read-HostRole (Join-Path (Split-Path $app.paths[0]) 'TE.WinRT.dll') ''}
}
@{executed=$false; displayHelpers=$roles; hosts=$hosts} | ConvertTo-Json -Depth 5 | Set-Content $Output
