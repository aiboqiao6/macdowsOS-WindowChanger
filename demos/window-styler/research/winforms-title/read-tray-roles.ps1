$ErrorActionPreference="Stop"
$il="C:/Program Files (x86)/Microsoft SDKs/Windows/v10.0A/bin/NETFX 4.8 Tools/ildasm.exe"
$roles=foreach($root in "C:/Program Files","C:/Program Files (x86)") {
    $file=Join-Path $root "IIS Express/iisexpresstray.dll"
    $lines=& $il /text /nobar /utf8 $file
    if($LASTEXITCODE){throw "Cannot inspect $file"}
    $calls=@()
    $methods=foreach($line in $lines){
        if($line -match 'newobj\s+instance void Microsoft\.IisExpress\.SysTray\.(\w+)::\.ctor' -and
           $Matches[1] -in "TrayAppHiddenForm","FailureNotification","AllRunningAppsWindow","SysTrayMessageDlg"){
            $calls+=$Matches[1]
        } elseif($line -match 'System.Windows.Window::ShowDialog\('){$calls+="Window.ShowDialog"}
        elseif($line -match '\bcall\s+.*\.Program::Execute\('){$calls+="Program.Execute"}
        elseif($line -match 'end of method (.+)$'){
            if($calls.Count){[pscustomobject]@{method=$Matches[1]; calls=$calls}}
            $calls=@()
        }
    }
    [pscustomobject]@{file=$file;sha256=(Get-FileHash $file).Hash;methods=@($methods);messageConstructors=@($lines -match 'newobj.*SysTrayMessageDlg::\.ctor').Count}
}
$roles | ConvertTo-Json -Depth 5
