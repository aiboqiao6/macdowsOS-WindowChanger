# Select the original designer dialogs by build architecture. Do not start either application.
param([Parameter(Mandatory)][string]$Build,[Parameter(Mandatory)][string]$Output,[switch]$Tool,[switch]$ProgressOnly,[switch]$Captionless,[switch]$Lists,[switch]$GridEditor,[switch]$ServerWindow,[switch]$AnchoredList,[switch]$Designer,[switch]$Choices,[switch]$ToggleEditors,[switch]$TreePicker,[switch]$GroupFields)
$ErrorActionPreference='Stop'
$bin=(Resolve-Path -LiteralPath "$Build/Release").Path
$dir=(New-Item -ItemType Directory -Path $Output).FullName
$defines=@(if($Tool){'/define:TOOL'} elseif($ProgressOnly){'/define:PROGRESS_ONLY'})
if ($Captionless -and ($Tool -or $ProgressOnly)) { throw 'Use -Captionless alone.' }
$fixture=if ($Captionless) {'CaptionlessForms'} else {'OwnedTemplates'}
$arch=if((Get-Content "$Build/runtime-Release.txt" -First 1) -like 'MacdowsStyleHook64-*'){'x64'}else{'x86'}
$mode='--owned-templates'
$extra=@()
if($GroupFields){
    if($PSBoundParameters.Keys.Where({$_ -notin 'GroupFields','Build','Output','Verbose','Debug','ErrorAction'}).Count){
        throw 'Use -GroupFields alone.'
    }
    $defines=@('/define:GROUP_FIELDS')
    $extra=@((Join-Path $PSScriptRoot 'GroupFields.cs'))
}
if($TreePicker){
    if($Tool -or $Captionless -or $ProgressOnly -or $Lists -or $GridEditor -or $ServerWindow -or $AnchoredList -or $Designer -or $Choices -or $ToggleEditors){
        throw 'Use -TreePicker alone.'
    }
    $defines=@('/define:TREE_PICKER')
}
if($ToggleEditors){
    if($Tool -or $Captionless -or $ProgressOnly -or $Lists -or $GridEditor -or $ServerWindow -or $AnchoredList -or $Designer -or $Choices){
        throw 'Use -ToggleEditors alone.'
    }
    $defines=@('/define:TOGGLE_EDITORS','/reference:System.Data.dll')
    $fixture='CaptionlessForms'
}
if($Choices){
    if($Tool -or $Captionless -or $ProgressOnly -or $Lists -or $GridEditor -or $ServerWindow -or $AnchoredList -or $Designer){
        throw 'Use -Choices alone.'
    }
    $defines=@('/define:CHOICES')
}
if($Designer){
    if($Tool -or $Captionless -or $ProgressOnly -or $Lists -or $GridEditor -or $ServerWindow -or $AnchoredList -or $arch -ne 'x64'){
        throw 'Use the x64 build with -Designer alone.'
    }
    $inventory=Get-Content "$PSScriptRoot/../../out/framework-inventory-20261212/shared-hosts/component-ui/forms-layouts.json" -Raw -Encoding UTF8 | ConvertFrom-Json
    $digest='488C0DC93D0327C9D50B27139D1F3F9859D1F60B89D4489BBCE20CBEADE24B21'
    $source=($inventory.records | Where-Object {$_.sha256 -eq $digest}).files[0]
    if((Get-FileHash -LiteralPath $source).Hash -ne $digest){throw 'Unknown designer library'}
    $base=Split-Path $source
    Copy-Item -LiteralPath $source,"$base/Microsoft.VisualStudio.DataTools.Interop.dll","$base/PublicAssemblies/Microsoft.VisualStudio.Interop.dll" -Destination $dir
    $defines=@('/define:DESIGNER')
    $extra=@((Join-Path $PSScriptRoot 'DesignerDialog.cs'))
}
if($AnchoredList){
    if($Tool -or $Captionless -or $ProgressOnly -or $Lists -or $GridEditor -or $ServerWindow){throw 'Use -AnchoredList alone.'}
    $fixture='AnchoredList'
    $mode='--manual-list'
}
if($ServerWindow){
    if($Tool -or $Captionless -or $ProgressOnly -or $Lists -or $GridEditor -or $arch -ne 'x64'){throw 'Use x64 and only -ServerWindow.'}
    $fixture='ServerWindow'
}
if($GridEditor){
    if($Tool -or $Captionless -or $ProgressOnly -or $Lists -or $arch -ne 'x64'){throw 'Use x64 and only -GridEditor.'}
    $inventory=Get-Content "$PSScriptRoot/../../out/framework-inventory-20261212/directory-supplement/forms-layouts.json" -Encoding UTF8 -Raw | ConvertFrom-Json
    $digest='B2094D475BED243A6315965728AF3D01890EEA18BEF3440F9202070400A0B902'
    $source=($inventory.records | Where-Object {$_.sha256 -eq $digest}).files[0]
    if((Get-FileHash -LiteralPath $source).Hash -ne $digest){throw 'Unreviewed grid editor'}
    Copy-Item -LiteralPath $source -Destination "$dir/editor.dll"
    $fixture='CaptionlessForms'
    $defines=@('/define:GRID_EDITOR')
}
$exe=Join-Path $dir "$fixture.exe"
if($Lists){
    if($Tool -or $Captionless -or $ProgressOnly -or $arch -ne 'x64'){throw 'Use the x64 build and only -Lists.'}
    $base="$env:ProgramFiles/Windows MultiPoint Server"
    $lib="$base/WmsAdminUILibrary.dll"
    if((Get-FileHash $lib).Hash -ne '6EE5C45F4281C1456D53DEE7985884CAF362EAFA5A2A7D604AF4BBD52377255F'){throw 'Unreviewed library'}
    Copy-Item $lib,"$base/WmsSvc.Interop.dll","$base/MultiPoint.dll","$base/Wms.AdminCommon.dll","$base/WmsUtils.dll" $dir
    $defines=@('/define:LISTS',"/reference:$lib")
}
if($ProgressOnly -and ($Tool -or $arch -ne 'x86')) { throw 'Use the Win32 build and only -ProgressOnly.' }
& "$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo "/platform:$arch" /target:winexe @defines "/out:$exe" (Join-Path $PSScriptRoot "$fixture.cs") @extra
if ($LASTEXITCODE) { throw 'Template fixture build failed' }
& "$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo "/platform:$arch" "/out:$dir/Driver.exe" (Join-Path $PSScriptRoot 'CheckRecreation.cs')
if ($LASTEXITCODE) { throw 'Controller driver build failed' }
$oldPath=$env:PATH
try {
    if($Lists){$env:PATH="$base;$oldPath"}
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 18000 --startup-desktop `
        "$dir/Driver.exe" "$bin/ControllerTestHost.exe" $exe "$dir/forms.log" $mode *> "$dir/process.log"
} finally { $env:PATH=$oldPath }
if ($LASTEXITCODE -or (Get-Content "$dir/forms.log" -Tail 1) -ne 'complete') {
    throw 'Check isolated template logs'
}
