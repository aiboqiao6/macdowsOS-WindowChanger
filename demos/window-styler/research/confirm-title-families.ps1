#requires -Version 7.0
# Read only files selected by the marker report. Record complete class combinations,
# never infer a writable title bar from names or from a system dialog import.
param([Parameter(Mandatory)][string]$Folder)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'pe-ui-imports.ps1')
$source = Get-Content "$Folder/title-families.json" -Raw | ConvertFrom-Json
$api = (Get-Content "$Folder/ui-entrypoints.json" -Raw | ConvertFrom-Json).records
$records = foreach ($item in $source.matches) {
    $markers = $item.markers
    if (!$item.tk -and 'CDialogImpl' -notin $markers.'WTL/ATL' -and !$markers.'Inno Setup') { continue }
    $row = @($api | Where-Object sha256 -eq $item.sha256)
    if ($row.Count -ne 1 -or $item.path -notin $row[0].paths) { throw 'Inventory mismatch' }
    $data = [IO.File]::ReadAllBytes($item.path)
    if ([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($data)) -ne $item.sha256) { throw 'Image changed' }
    $text = [Text.Encoding]::Latin1.GetString($data)
    $proof = [ordered]@{}
    if ($item.tk) {
        $link = $item.tk
        if ((Get-FileHash -LiteralPath $link.host).Hash -ne $link.hostHash -or
            (Get-FileHash -LiteralPath $link.script).Hash -ne $link.scriptHash) { throw 'Tk files changed' }
        $proof.tkImports = @((Read-ImageMetadata $link.host).imports | Where-Object family -eq 'Tk')
        if (!$proof.tkImports.Count -or !$link.wm.title -or !$link.wm.protocol) { continue }
        $proof.wm = $link.wm
        $type = 'Tk script launcher'
    } elseif ($markers.'Inno Setup') {
        $a = [regex]::Match($text, 'Inno Setup Setup Data \(([.0-9]+)\)')
        $b = [regex]::Match($text, 'Inno Setup Messages \(([.0-9]+)\)')
        if (!$a.Success -or !$b.Success -or $a.Groups[1].Value -ne $b.Groups[1].Value -or
            !$text.Contains('InnoSetupLdrWindow')) { continue }
        $proof.loaderClass = 'InnoSetupLdrWindow'
        $proof.dataAndMessages = $a.Groups[1].Value
        $type = 'Inno Setup loader'
    } else {
        $names = [regex]::Matches($text,'\.\?AV[?A-Za-z0-9_@$]{1,240}@@(?=\x00)').Value
        $proof.dialog = @($names -cmatch '^\.\?AV\?\$CDialogImpl@V.+@@VCWindow@ATL@@@ATL@@$')
        $proof.base = @($names -ceq '.?AV?$CDialogImplBaseT@VCWindow@ATL@@@ATL@@')
        $proof.indirect = @($names -cmatch '^\.\?AV\?\$CIndirectDialogImpl@V.+@@VCMemDlgTemplate@WTL@@.+@WTL@@$')
        $proof.dialogApi = $row[0].hints.'dialog-template'
        if (!$proof.dialog.Count -or !$proof.base.Count -or !$proof.dialogApi) { continue }
        $type = if ($proof.indirect.Count) { 'WTL indirect dialog on ATL' } else { 'ATL dialog' }
    }
    [ordered]@{ sha256=$item.sha256; machine=$row[0].machine; kind=$type; evidence=$proof; layoutVerified=$false }
}
[ordered]@{ groups=@($records); scope='Framework or launcher evidence only. No target application launched.' } |
    ConvertTo-Json -Depth 8 | Set-Content -Encoding utf8 "$Folder/title-family-proof.json"
$records | ForEach-Object { $_.kind + ' ' + $_.machine }
