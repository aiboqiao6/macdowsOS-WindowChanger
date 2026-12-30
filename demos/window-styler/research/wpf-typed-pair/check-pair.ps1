param([string]$Build='../../out/title-layout-current-x64',[switch]$Win32,[switch]$FirstPaint,
      [string]$Output='out/wpf-store1')
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/../.."
try {
    $platform=if($Win32){'x86'}else{'x64'}
    $kind=if($FirstPaint){'winexe'}else{'exe'}
    $dest=(New-Item -ItemType Directory -Force "$Output/$platform").FullName
    $lib=Get-Content "$Build/runtime-Release.txt" | Where-Object {$_ -match '^MacdowsWpfManaged-[0-9a-f]+\.dll$'}
    Copy-Item "$Build/Release/$lib" $dest -Force
    $net="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319"
    $exe="$dest/TypedPair-$kind.exe"
    & "$net/csc.exe" /nologo "/platform:$platform" "/target:$kind" "/out:$exe" "/r:$dest/$lib" /r:System.Xaml.dll `
        "/r:$net/WPF/PresentationFramework.dll" "/r:$net/WPF/PresentationCore.dll" "/r:$net/WPF/WindowsBase.dll" `
        "/r:$net/WPF/UIAutomationProvider.dll" "/r:$net/WPF/UIAutomationTypes.dll" (Resolve-Path ./research/wpf-typed-pair/TypedPair.cs).Path
    if($LASTEXITCODE){throw 'Build failed'}
    if ($FirstPaint) {
        & "$PSScriptRoot/../wpf-group-title/check.ps1" -Build $Build -Executable $exe -Component "$dest/$lib"
    } else {
        & ../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe --inactive --timeout-ms 14000 --startup-desktop $exe *> "$dest/check.log"
        $code=$LASTEXITCODE
        Get-Content "$dest/check.log"
        if($code){throw "Host failed $code"}
    }
} finally {Pop-Location}

