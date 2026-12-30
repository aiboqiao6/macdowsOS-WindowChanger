[CmdletBinding()]
param([string]$Destination = (Join-Path $PSScriptRoot 'QtHost.exe'))
$ErrorActionPreference='Stop'
$compiler="$env:windir\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
& $compiler /nologo /optimize+ /target:winexe /platform:x64 /r:System.Web.Extensions.dll /r:System.Windows.Forms.dll "/out:$Destination" "$PSScriptRoot\qt-host-start.cs"
if ($LASTEXITCODE -ne 0) {throw 'QtHost compilation failed'}
