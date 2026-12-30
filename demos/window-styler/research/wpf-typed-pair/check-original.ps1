param([string]$Build='../../out/title-layout-current-x64',[switch]$FirstPaint,[switch]$Win32,
      [string]$Component,[string]$Output='out/wpf-original-pair1')
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/../.."
try {
    if (!$Component) { $Component=(Get-Content out/wpf-store1/managed-titles.json -Raw | ConvertFrom-Json).records[0].path }
    $component=(Resolve-Path -LiteralPath $Component).Path
    $sig=Get-AuthenticodeSignature -LiteralPath $component
    if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Subject -notmatch 'CN=Microsoft Corporation,' -or
        (Get-FileHash -LiteralPath $component).Hash -ne '04E885DD22C27C0EE0FB1AF75B3989FE1748EB070635FFEB2DCD8DB18FDAFBFE') {
        throw 'Expected the reviewed Microsoft-signed component'
    }
    $platform=if($Win32){'x86'}else{'x64'}
    $kind=if($FirstPaint){'winexe'}else{'exe'}
    $dest=(New-Item -ItemType Directory -Force "$Output/$platform").FullName
    $lib=Get-Content "$Build/runtime-Release.txt" | Where-Object {$_ -match '^MacdowsWpfManaged-[0-9a-f]+\.dll$'}
    Copy-Item "$Build/Release/$lib" $dest -Force
    $net="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319"
    $exe="$dest/OriginalPair-$kind.exe"
    $refs=@('PresentationFramework','PresentationCore','WindowsBase','UIAutomationProvider','UIAutomationTypes') | ForEach-Object {"/r:$net/WPF/$_.dll"}
    & "$net/csc.exe" /nologo "/platform:$platform" "/target:$kind" "/out:$exe" "/r:$dest/$lib" /r:System.Xaml.dll @refs (Resolve-Path "$PSScriptRoot/OriginalPair.cs").Path
    if($LASTEXITCODE){throw 'Build failed'}
    if ($FirstPaint) {
        & "$PSScriptRoot/../wpf-group-title/check.ps1" -Build $Build -Executable $exe -Component $component
    } else {
        & "../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 16000 --startup-desktop $exe --actions $component *> "$dest/check.log"
        $code=$LASTEXITCODE
        Get-Content "$dest/check.log"
        if($code){throw "Host failed $code"}
    }
} finally {Pop-Location}
