# Build a standalone host for installed PlatformUI controls. No IDE session or repository is opened.
param(
    [Parameter(Mandatory)][string]$Ide,
    [string]$Build='../../out/title-layout-current-x64',
    [string]$Output,
    [switch]$Themed,
    [switch]$Docked,
    [switch]$Complete,
    [switch]$BorderDialog,
    [switch]$Stacked,
    [switch]$NaturalHeight,
    [switch]$FirstPaint
)
$ErrorActionPreference='Stop'
$Ide=(Resolve-Path -LiteralPath $Ide).Path
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    if ($NaturalHeight -and !($Docked -and $FirstPaint)) {throw 'Use -NaturalHeight with -Docked -FirstPaint'}
    if ($Stacked -and !($Complete -and $FirstPaint)) {throw 'Use -Stacked with -Complete -FirstPaint'}
    $defines=@(if($NaturalHeight){'/define:NATURAL_HEIGHT'}; if($Stacked){'/define:STACKED'})
    if ($BorderDialog) {
        if ($Complete -or $Docked -or $Themed) {throw 'Choose a single dialog family'}
        $module='CommonExtensions/Microsoft/TeamFoundation/Team Explorer/Microsoft.TeamFoundation.Git.HostingProvider.GitHub.dll'
        $source=(Resolve-Path "$PSScriptRoot/CompleteDialog.cs").Path
        $defines+='/define:BORDER_DIALOG'
        $source=@($source,(Resolve-Path "$PSScriptRoot/BorderDialog.cs").Path)
        if (!$Output) {$Output='out/wpf-border-original1'}
    } elseif ($Complete) {
        if ($Docked -or $Themed) {throw 'Choose a single dialog family'}
        $module='CommonExtensions/Microsoft/TeamFoundation/Team Explorer/Microsoft.TeamFoundation.Git.Provider.dll'
        $source=(Resolve-Path "$PSScriptRoot/CompleteDialog.cs").Path
        if (!$Output) {
            $Output='out/wpf-complete-dialog1'
            if ($FirstPaint) { $Output+=if ($Stacked) {'/stacked'} else {'/docked'} }
        }
    } elseif ($Docked) {
        if ($Themed) {throw 'Choose a single dialog template'}
        $module='CommonExtensions/Microsoft/TeamFoundation/Team Explorer/Microsoft.TeamFoundation.Git.Controls.dll'
        $source=(Resolve-Path "$PSScriptRoot/DockedHost.cs").Path
        if (!$Output) {$Output='out/wpf-docked-original1'}
    } elseif ($Themed) {
        $module='CommonExtensions/Microsoft/TailoredProjectServices/Microsoft.VisualStudio.AppxPackage.dll'
        $source=(Resolve-Path "$PSScriptRoot/../wpf-themed/ThemedHost.cs").Path
        if (!$Output) {$Output='out/wpf-themed1'}
    } else {
        $module='CommonExtensions/Microsoft/TeamFoundation/Team Explorer/Microsoft.TeamFoundation.Git.Provider.dll'
        $source=(Resolve-Path "$PSScriptRoot/DialogHost.cs").Path
        if (!$Output) {$Output='out/wpf-dialogbar1'}
    }
    $component=(Resolve-Path -LiteralPath (Join-Path $Ide $module)).Path
    if ($BorderDialog) {$defines+="/r:$component"}
    $release=(Resolve-Path "$Build/Release").Path
    $lib=Get-Content "$Build/runtime-Release.txt" | Where-Object {$_ -match '^MacdowsWpfManaged-[0-9a-f]+\.dll$'}
    if (!$lib) {throw 'Missing WPF adapter in build manifest'}
    $rev=($lib -split '-')[1].Split('.')[0]
    $dest=(New-Item -ItemType Directory -Path $Output -Force).FullName
    Copy-Item -LiteralPath "$release/$lib" -Destination $dest -Force
    $net="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319"
    $kind=if($FirstPaint){'winexe'}else{'exe'}
    $exe=Join-Path $dest (([IO.Path]::GetFileNameWithoutExtension(@($source)[-1]))+"-$kind.exe")
    & "$net/csc.exe" /nologo @defines "/target:$kind" "/out:$exe" "/r:$dest/$lib" /r:System.Xaml.dll `
        "/r:$net/WPF/PresentationFramework.dll" "/r:$net/WPF/PresentationCore.dll" "/r:$net/WPF/WindowsBase.dll" `
        "/r:$net/WPF/UIAutomationProvider.dll" "/r:$net/WPF/UIAutomationTypes.dll" $source
    if($LASTEXITCODE){throw 'Host build failed'}
    if ($FirstPaint) {
        & "$PSScriptRoot/../wpf-group-title/check.ps1" -Build $Build -Executable $exe -Component $component
    } else {
        $log="$dest/controls-$rev.log"
        & "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 14000 --startup-desktop $exe $Ide $component *> $log
        $code=$LASTEXITCODE
        Get-Content $log
        if ($code) {throw "Host failed $code"}
    }
} finally {Pop-Location}
