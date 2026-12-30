param(
    [Parameter(Mandatory)][string]$Library,
    [Parameter(Mandatory)][string]$Output,
    [switch]$Automatic,
    [switch]$Mirror,
    [ValidateRange(96,384)][int]$Dpi=96,
    [string]$FormLayouts,
    [string]$NavigationLayout,
    [string]$ChoiceLayout,
    [string]$PairedLayout,
    [switch]$ButtonInset,
    [string]$RowLayouts,
    [string]$PromptLayout,
    [string]$FlexibleLayout,
    [string]$DialogLayouts,
    [string]$Build='../../out/title-layout-current-x64'
)
$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $dll=(Resolve-Path -LiteralPath $Library).Path
    if ((Get-FileHash $dll).Hash -ne 'F40CA79ECC4D6F1BF92808C4A3662FD5F44A6632D578A3E14032893BE0B931D3') {
        throw 'This isolated fixture requires the inspected x64 DuiLib build.'
    }
    $out=(New-Item -ItemType Directory -Force -Path $Output).FullName
    $layout=Join-Path (Split-Path $dll) 'res/layout'
    $extra=@()
    if ($NavigationLayout) { $extra=@('--navigation',(Resolve-Path -LiteralPath $NavigationLayout).Path) }
    if ($ChoiceLayout) { $extra=@('--choice',(Resolve-Path -LiteralPath $ChoiceLayout).Path) }
    if ($PairedLayout) { $extra=@('--paired',(Resolve-Path -LiteralPath $PairedLayout).Path) }
    if ($FormLayouts) { $extra=@('--forms',(Resolve-Path -LiteralPath $FormLayouts).Path) }
    if ($RowLayouts) { $extra=@('--rows',(Resolve-Path -LiteralPath $RowLayouts).Path) }
    if ($FlexibleLayout) { $extra=@('--flexible',(Resolve-Path -LiteralPath $FlexibleLayout).Path) }
    if ($PromptLayout) { $extra=@('--prompt',(Resolve-Path -LiteralPath $PromptLayout).Path) }
    if ($DialogLayouts) { $extra=@('--dialogs',(Resolve-Path -LiteralPath $DialogLayouts).Path) }
    & python -B "$PSScriptRoot/prepare-split.py" "$layout/HWSettingsUI.xml" "$layout/HWSettingsUI_Subpages.xml" "$out/split.xml" --notice "$layout/HWFrameworkNotice.xml" @extra
    if($LASTEXITCODE){throw 'Incomplete layout'}
    $vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    $vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $vc=Join-Path $vs 'VC/Auxiliary/Build/vcvars64.bat'
    $exe=Join-Path $out 'SharedLayout.exe'
    $cmd='call "'+$vc+'" >nul && cl /nologo /std:c++20 /MD /EHsc /utf-8 /DUNICODE /D_UNICODE /Fo"'+$out+'\Shared.obj" /Fe"'+$exe+'" "'+$PSScriptRoot+'\Shared.cpp" /link user32.lib ole32.lib comctl32.lib gdi32.lib'
    & cmd.exe /d /c $cmd
    if ($LASTEXITCODE) {throw 'Build failed'}
    $adapter=@(Get-Content "$Build/runtime-Release.txt" | Where-Object { $_ -match '^MacdowsDuiShared-' })
    if($adapter.Count -ne 1){throw 'Expected one shared DuiLib runtime'}
    $runtime=(Resolve-Path -LiteralPath "$Build/Release/$($adapter[0])").Path
    Write-Output $runtime
    $fixture=@($exe,$dll,"$out/split.xml")
    if($NavigationLayout) {
        $fixture+=@((Resolve-Path "$Build/Release/ControllerTestHost.exe").Path,"$out/navigation.xml","--navigation")
    } elseif($ChoiceLayout) {
        $fixture+=@((Resolve-Path "$Build/Release/ControllerTestHost.exe").Path,"$out/choice.xml","--choice")
    } elseif($PairedLayout) {
        $fixture+=@((Resolve-Path "$Build/Release/ControllerTestHost.exe").Path,"$out/paired.xml","--paired")
    } elseif($ButtonInset) {
        if (!$FormLayouts -or !(Test-Path "$out/form-button.xml") -or !(Test-Path "$out/form-button-hint.xml")) {throw 'Expected a button-inset form'}
        $fixture+=@((Resolve-Path "$Build/Release/ControllerTestHost.exe").Path,"$out/form-button-hint.xml","--forms","$out/form-button.xml")
    } elseif($FlexibleLayout) {
        $fixture+=@((Resolve-Path "$Build/Release/ControllerTestHost.exe").Path,"$out/flexible.xml","--flexible")
    } elseif($PromptLayout) {
        $fixture+=@((Resolve-Path "$Build/Release/ControllerTestHost.exe").Path,"$out/prompt.xml","--prompt")
    } elseif($DialogLayouts) {
        $fixture+=@((Resolve-Path "$Build/Release/ControllerTestHost.exe").Path,"$out/dialog-nested.xml",
                    "--dialogs","$out/dialog-pair.xml","$out/dialog-spaced.xml")
    } elseif($RowLayouts) {
        $samples=@(Get-Content "$out/row-layouts.json" -Raw | ConvertFrom-Json | Where-Object { $_.sample } | ForEach-Object {Join-Path $out $_.sample})
        $fixture+=@((Resolve-Path "$Build/Release/ControllerTestHost.exe").Path,"$out/pages.xml","--rows")+$samples
    } elseif($FormLayouts) {
        $fixture+=@((Resolve-Path "$Build/Release/ControllerTestHost.exe").Path,"$out/form-symmetric.xml","--forms","$out/form-leading.xml")
    } elseif($Automatic -or $Mirror) {
        $fixture+=@((Resolve-Path "$Build/Release/ControllerTestHost.exe").Path,"$out/notice.xml")
        if ($Mirror) { $fixture+="--mirror" }
    } else {
        $fixture+=$runtime
    }
    if($Dpi -ne 96) { $fixture+=@("--dpi",$Dpi) }
    & "$Build/Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 22000 --startup-desktop @fixture *> "$out/desktop.log"
    $code=$LASTEXITCODE
    Get-Content "$out/desktop.log"
    if($code){throw "Isolated test failed: $code"}
} finally {
    Pop-Location
}
