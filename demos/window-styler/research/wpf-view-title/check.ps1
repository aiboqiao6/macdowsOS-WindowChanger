param([string]$Build='../../out/title-layout-current-x64',[switch]$FirstPaint,
      [string]$Output='out/wpf26',[string]$Component="${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/setup.exe")
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/../.."
try {
    $component=(Resolve-Path -LiteralPath $Component).Path
    $sig=Get-AuthenticodeSignature -LiteralPath $component
    if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Subject -notmatch 'CN=Microsoft Corporation,' -or
        (Get-FileHash -LiteralPath $component).Hash -ne 'FFCEC84BDA5C630D7CC29D233EBC6EA669C2B5A437130DEE8973FEED51D184B9') {
        throw 'Expected the reviewed Microsoft-signed component'
    }
    $kind=if($FirstPaint){'winexe'}else{'exe'}
    $dest=(New-Item -ItemType Directory -Force "$Output/view").FullName
    $lib=Get-Content "$Build/runtime-Release.txt" | Where-Object {$_ -match '^MacdowsWpfManaged-[0-9a-f]+\.dll$'}
    Copy-Item "$Build/Release/$lib" $dest -Force
    $net="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319"
    $exe="$dest/OriginalView-$kind.exe"
    $refs=@('PresentationFramework','PresentationCore','WindowsBase','UIAutomationProvider','UIAutomationTypes') | ForEach-Object {"/r:$net/WPF/$_.dll"}
    # Resolve the application-root URI from the title dictionary in the original assembly.
    $shim="$dest/OriginalView-$kind.g.resources"
    $writer=[Resources.ResourceWriter]::new($shim)
    try {
        $xml='<ResourceDictionary xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" Source="/setup;component/Styles/CrispImageStyles.xaml" />'
        $writer.AddResource('styles/crispimagestyles.xaml',[IO.MemoryStream]::new([Text.Encoding]::UTF8.GetBytes($xml)),$true)
    } finally { $writer.Dispose() }
    & "$net/csc.exe" "/res:$shim,OriginalView-$kind.g.resources" /nologo /platform:x64 "/target:$kind" "/out:$exe" "/r:$dest/$lib" /r:System.Xaml.dll @refs (Resolve-Path "$PSScriptRoot/OriginalView.cs").Path
    if($LASTEXITCODE){throw 'Build failed'}
    if ($FirstPaint) {
        & "$PSScriptRoot/../wpf-group-title/check.ps1" -Build $Build -Executable $exe -Component $component
    } else {
        & "$Build/Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 16000 --startup-desktop $exe --actions $component *> "$dest/check.log"
        $code=$LASTEXITCODE
        Get-Content "$dest/check.log" -First 18
        if($code){throw "Host failed $code"}
    }
} finally {Pop-Location}

