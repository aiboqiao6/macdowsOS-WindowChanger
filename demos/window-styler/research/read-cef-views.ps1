# Inspect only the inventory's CEF hosts. Neither the host nor the library is loaded.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Inventory,
      [Parameter(Mandatory)][string]$Dumpbin,
      [Parameter(Mandatory)][string]$OutputPath)
$ErrorActionPreference='Stop'
$binary=(Resolve-Path -LiteralPath $Dumpbin).Path
$report=Get-Content -LiteralPath $Inventory -Raw | ConvertFrom-Json -DateKind String
$views=@('cef_window_create_top_level','cef_panel_create','cef_label_button_create',
    'cef_menu_button_create','cef_browser_view_create','cef_browser_view_get_for_browser')
$checks=$views+@('cef_browser_host_create_browser','cef_browser_host_create_browser_sync',
    'CreateWindowExW','CreateWindowExA','GetParent','SetParent','RegisterClassExW','RegisterClassExA')
function Read-CefSymbols([string]$Image,[bool]$Exports) {
    $mode=if($Exports){'/exports'}else{'/imports'}
    $lines=& $binary /nologo $mode $Image
    if($LASTEXITCODE){throw "Cannot read $mode on $Image"}
    $source=$null
    foreach($line in $lines){
        if(!$Exports -and $line -match '^    (\S+\.dll)\s*$'){$source=$Matches[1];continue}
        if($Exports){
            if($line -notmatch '^\s*\d+\s+[\dA-F]+\s+[\dA-F]+\s+(\S+)'){continue}
        } elseif(!$source -or $line -notmatch '^\s+(?:[\dA-F]{8,16}\s+)?[\dA-F]+\s+(\S+)\s*$'){continue}
        if($Matches[1] -cin $checks){[pscustomobject]@{symbol=$Matches[1];library=$source}}
    }
}
function Test-LocalFile([string]$Path){
    if($Path -notmatch '^[A-Za-z]:\\' -or ![IO.File]::Exists($Path)){throw "Missing local image $Path"}
    for($part=$Path;$part;$part=[IO.Path]::GetDirectoryName($part)){
        if([int][IO.File]::GetAttributes($part) -band 0x441400){throw "Non-local image $part"}
    }
}
$entries=@(foreach($group in $report.assigned){
    $contract=$group.contracts.'CEF browser host'
    if(!$contract){continue}
    $library=@($contract | Where-Object symbol -eq 'cef_initialize' | Select-Object -ExpandProperty library -Unique)
    if($library.Count -ne 1 -or $library[0] -notmatch '^[\w.-]+\.dll$'){throw 'Unresolved CEF library'}
    foreach($file in $group.paths){
        Test-LocalFile $file
        if((Get-FileHash -LiteralPath $file).Hash -ne $group.sha256){throw "Refresh inventory for $file"}
        $runtime=Join-Path (Split-Path -LiteralPath $file) $library[0]
        Test-LocalFile $runtime
        $imports=@(Read-CefSymbols $file $false)
        $exports=@(Read-CefSymbols $runtime $true | ForEach-Object symbol)
        $direct=@($imports | Where-Object {$_.symbol -cin $views -and $_.library -eq $library[0]} | ForEach-Object symbol)
        [pscustomobject]@{
            path=$file;sha256=$group.sha256;machine=$group.machine;runtime=$runtime
            runtimeVersion=[Diagnostics.FileVersionInfo]::GetVersionInfo($runtime).FileVersion
            runtimeHash=(Get-FileHash -LiteralPath $runtime).Hash
            viewsExports=@($exports|Where-Object {$_ -cin $views})
            viewsImports=$direct
            hostCreationImports=@($imports|Where-Object {$_.symbol -notin $views})
            layoutVerified=$false;captionOwner='unverified'
        }
    }
})
if(!$entries.Count){throw 'No CEF role in input'}
$result=[pscustomobject]@{source=$Inventory;capturedAt=$report.capturedAt;observedAt=[DateTimeOffset]::Now.ToString('o')
    scope='Named imports and adjacent runtime exports only. Dynamic calls and window ownership unknown.'
    entries=$entries}
$result |ConvertTo-Json -Depth 6|Set-Content -LiteralPath $OutputPath -Encoding utf8NoBOM
$entries|Select-Object machine,runtimeVersion,viewsExports,viewsImports,hostCreationImports|Format-List
