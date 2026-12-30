# Inspect metadata only. Do not execute the notification sender or activate any protocol.
$ErrorActionPreference = 'Stop'
$reader = "${env:ProgramFiles(x86)}/Microsoft SDKs/Windows/v10.0A/bin/NETFX 4.8 Tools/ildasm.exe"
$file = "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/Microsoft.VisualStudio.Setup.ToastNotification.exe"
$lines = & $reader /text /nobar /utf8 $file
if ($LASTEXITCODE -or !($lines -match '^\s*\.entrypoint')) { throw 'Could not inspect notification entry point' }
$calls = @()
$methods = foreach ($line in $lines) {
    if ($line -match '\b(callvirt|call|newobj)\s+.*?\.(ToastButton|ToastContentBuilder|ToastNotificationManagerCompat|IToast|Toast|ToastNotificationService)::(\.ctor|AddButton|SetContent|SetProtocolActivation|WasCurrentProcessToastActivated|Show|ShowToastNotification)\(') {
        $calls += "$($Matches[2])::$($Matches[3])"
    } elseif ($line -match 'end of method (.+)$') {
        if ($calls.Count) { [pscustomobject]@{ method=$Matches[1]; calls=$calls } }
        $calls = @()
    }
}
[pscustomobject]@{
    path = $file
    sha256 = (Get-FileHash -LiteralPath $file).Hash
    methods = @($methods)
    desktopReferences = @($lines -match '^\.assembly extern (PresentationFramework|System\.Windows\.Forms|Microsoft\.UI\.Xaml)\b')
    directWindowCalls = @($lines -match '::(CreateWindow(Ex)?[WA]?|ShowDialog|SetWindowText[WA]?|ShowWindow)\(|pinvokeimpl\(.*user32')
} | ConvertTo-Json -Depth 5
