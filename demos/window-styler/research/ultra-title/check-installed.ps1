param(
    [Parameter(Mandatory)][string]$Build,
    [Parameter(Mandatory)][string]$Application,
    [switch]$Existing,
    [switch]$Dialogs,
    [switch]$Mirror,
    [switch]$StockPicker,
    [switch]$PickerResponse,
    [switch]$About,
    [switch]$Progress,
    [switch]$Protected,
    [switch]$Close
)
$ErrorActionPreference='Stop'
$release=(Resolve-Path -LiteralPath (Join-Path $Build 'Release')).Path
$app=(Resolve-Path -LiteralPath $Application).Path
# The private-desktop check starts an empty instance of the recorded test fixture only.
if ((Get-FileHash -LiteralPath $app -Algorithm SHA256).Hash -ne 'CEB59F3528A5431D599A8A5BB9E41F97DCBC49E4D1CDB08EB71BF7739069F53E') {
    throw 'The installed sample differs from the recorded blank-start fixture.'
}
$name=[IO.Path]::GetFileNameWithoutExtension($app)
if(Get-Process -Name $name,WindowStyler,ControllerTestHost,WindowChangerUI -ErrorAction SilentlyContinue){
    throw 'Existing application or controller left intact.'
}
$test=(New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot ('../../out/ultra-kit/frame-check1/live-'+(Get-Date -Format 'yyyyMMdd-HHmmssfff')))).FullName
$test
$csc="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe"
if (($StockPicker -and $Existing) -or @($Mirror,$Dialogs,$Progress,$Protected,$Close,$About,$StockPicker,$PickerResponse).Where({$_}).Count -gt 1) { throw 'Choose a single test mode.' }
if ($Progress -or $Protected) {
    if (Get-Process EXCEL -ErrorAction SilentlyContinue) { throw 'Leave existing Excel sessions intact.' }
    $fixture=Join-Path $PSScriptRoot '../../out/device-coverage-20261205/excel-find-formal-leading/workbook.xlsx'
    if ((Get-FileHash -LiteralPath $fixture).Hash -ne '12CB7A273A874FD9C9AB0321F9A376F9395A0FC7F0C8B1A7DCFC9D9EC16CF949') {
        throw 'Expected the known blank workbook without content or links.'
    }
    Copy-Item -LiteralPath $fixture -Destination "$test/right.xlsx"
    if ($Protected) {
        # Generate an empty, disposable input. No supplied workbook or password is used.
        $lib=Join-Path $PSScriptRoot '../../out/ultra-kit/protected-fixture1/lib'
        @'
import io, secrets, sys, zipfile
sys.path.insert(0,sys.argv[1])
from msoffcrypto.format.ooxml import OOXMLFile
with open(sys.argv[2],"rb") as src:
    blank=io.BytesIO(src.read())
# Keep the tiny OOXML package above the compound-file mini-stream threshold.
with zipfile.ZipFile(blank,"a") as z:
    z.comment=b" " * 4096
blank.seek(0)
with open(sys.argv[3],"xb") as dest:
    OOXMLFile(blank).encrypt(secrets.token_urlsafe(18),dest)
'@ | python -B - $lib $fixture "$test/left.xlsx"
        if ($LASTEXITCODE) {throw 'Could not prepare the blank protected workbook.'}
    } else {
        Copy-Item -LiteralPath $fixture -Destination "$test/left.xlsx"
    }
}
$wpf="$env:WINDIR/Microsoft.NET/Framework/v4.0.30319/WPF"
$refs=@('WindowsBase','UIAutomationClient','UIAutomationTypes') | ForEach-Object { "/reference:$wpf/$_.dll" }
& $csc @refs /nologo /platform:x86 /reference:Accessibility.dll /main:InstalledRibbon /optimize+ "/out:$test/Driver.exe" (Join-Path $PSScriptRoot 'InstalledRibbon.cs') (Join-Path $PSScriptRoot '../winforms-title/CheckRecreation.cs') (Join-Path $PSScriptRoot 'InstalledDialogs.cs')
if($LASTEXITCODE){throw 'Installed Ribbon driver build failed.'}
$options=@()
if($About){$options+='--about'}
if($Mirror){$options+='--mirror'}
if($Dialogs){$options+='--dialogs'}
if($StockPicker){$options+='--stock-picker'}
if($PickerResponse){$options+='--picker-response'}
if($Progress){$options+='--progress'}
if($Protected){$options+='--protected'}
if($Close){$options+='--close'}
if($Existing){$options+='--existing'}
& "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 24000 --startup-desktop "$test/Driver.exe" "$release/ControllerTestHost.exe" $app $test @options *> "$test/desktop.log"
$rc=$LASTEXITCODE
Get-Content -LiteralPath "$test/desktop.log" | Where-Object { $_ -notmatch "^(slot=[0-2] pixels=|PASS printed caption|PASS enabled action)" }
if($rc){throw "Installed Ribbon check failed with exit code $rc."}
