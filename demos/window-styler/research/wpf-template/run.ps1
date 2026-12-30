param(
    [Parameter(Mandatory)][string]$ReleaseDirectory,
    [Parameter(Mandatory)][string]$Runner,
    [ValidateSet('x86','x64')][string]$Platform='x64'
)
$ErrorActionPreference='Stop'
$framework=Join-Path $env:WINDIR 'Microsoft.NET/Framework/v4.0.30319'
$refs=@('PresentationFramework','PresentationCore','UIAutomationProvider','UIAutomationTypes','WindowsBase') |
    ForEach-Object {"/reference:$framework\WPF\$_.dll"}
$refs+='/reference:System.Xaml.dll','/reference:Accessibility.dll'
$libs=@(Get-ChildItem -LiteralPath $ReleaseDirectory -File -Filter 'MacdowsWpfManaged-*.dll')
if($libs.Count -ne 1){throw 'Select a release directory with exactly one WPF managed assembly'}
$temp=New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString()))
try {
    $dll=Copy-Item -LiteralPath $libs[0].FullName -Destination $temp.FullName -PassThru
    $exe=Join-Path $temp.FullName 'ArtworkTests.exe'
    & "$framework/csc.exe" /nologo /target:exe "/platform:$Platform" "/out:$exe" @refs "/reference:$($dll.FullName)" (Join-Path $PSScriptRoot ArtworkTests.cs)
    if($LASTEXITCODE){throw 'Template test compilation failed'}
    & $Runner --inactive --timeout-ms 14000 --startup-desktop $exe
    if($LASTEXITCODE){throw "Template test failed ($LASTEXITCODE)"}
} finally {
    foreach($file in @($exe,$dll.FullName)){
        if($file -and (Test-Path -LiteralPath $file)){Remove-Item -LiteralPath $file}
    }
    [IO.Directory]::Delete($temp.FullName)
}

