#requires -Version 7.0
# Use the actual local binaries and XAML resources without touching package data.
param([Parameter(Mandatory)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
$term=Get-AppxPackage -Name Microsoft.WindowsTerminal
$ui=@($term.Dependencies | Where-Object Name -eq 'Microsoft.UI.Xaml.2.8')
if ($term.Architecture -ne 'X64' -or $ui.Count -ne 1) { throw 'Expected an x64 Terminal and its matching XAML dependency' }
$root=(New-Item -ItemType Directory -Path $OutputDirectory).FullName
$stage=(New-Item -ItemType Directory -Path "$root/portable").FullName
$pri=(New-Item -ItemType Directory -Path "$root/inputs").FullName
$makepri=(Get-ChildItem -Path "${env:ProgramFiles(x86)}/Windows Kits/10/bin/*/x64/makepri.exe" | Sort-Object FullName | Select-Object -Last 1).FullName
if (!$makepri) { throw 'Windows SDK MakePri required' }
$files=foreach ($pkg in $term,$ui[0]) {
    $source=$pkg.InstallLocation
    foreach ($item in Get-ChildItem -LiteralPath $source) {
        if ($item.PSIsContainer) {
            if ($item.Name -in 'Images','ProfileIcons','ProfileGeneratorIcons','Microsoft.UI.Xaml') {
                Copy-Item -LiteralPath $item.FullName -Destination $stage -Recurse
            }
            continue
        }
        if ($item.Name -eq 'resources.pri') { $dest="$pri/$($pkg.Name).pri" }
        elseif ($item.Extension -in '.exe','.dll','.ttf' -or $item.Name -eq 'defaults.json') { $dest="$stage/$($item.Name)" }
        else { continue }
        Copy-Item -LiteralPath $item.FullName -Destination $dest
        $hash=(Get-FileHash -LiteralPath $item.FullName).Hash
        if ($hash -ne (Get-FileHash -LiteralPath $dest).Hash) { throw "Copy mismatch $dest" }
        [pscustomobject]@{Package=$pkg.PackageFullName;Name=$item.Name;SHA256=$hash}
    }
}
$files | ConvertTo-Json | Set-Content "$root/inputs.json"
# Combine both packages' resource maps for a process without package identity.
& $makepri createconfig /cf "$root/config.xml" /dq en-US *> "$root/config.log"
if ($LASTEXITCODE) { throw 'Cannot generate resource configuration' }
[xml]$config=Get-Content -LiteralPath "$root/config.xml" -Raw
[void]$config.resources.RemoveChild($config.resources.packaging)
# For packaged execution Compact.xbf is just a forwarder to the XAML
# dependency. Use the dependency's real dictionary in the private map.
$maps=(New-Item -ItemType Directory -Path "$root/maps").FullName
Copy-Item "$pri/Microsoft.UI.Xaml.2.8.pri" $maps
& $makepri dump /if "$pri/Microsoft.WindowsTerminal.pri" /of "$root/terminal.xml" /dt detailed *> "$root/dump.log"
if ($LASTEXITCODE) { throw 'Cannot read the local application map' }
[xml]$appMap=Get-Content "$root/terminal.xml" -Raw
$compact=$appMap.SelectSingleNode("//NamedResource[@uri='ms-resource://Microsoft.WindowsTerminal/Files/Microsoft.UI.Xaml/DensityStyles/Compact.xbf']")
$forward=[Text.Encoding]::Unicode.GetString([Convert]::FromBase64String($compact.Candidate.Base64Value))
if (!$forward.Contains('ms-appx://Microsoft.UI.Xaml.2.8/Microsoft.UI.Xaml/DensityStyles/Compact.xaml')) { throw 'Unexpected Compact resource' }
[void]$compact.ParentNode.RemoveChild($compact)
$appMap.Save("$maps/terminal.pri.xml")
$extra=$config.CreateElement('indexer-config')
$extra.SetAttribute('type','priinfo')
foreach ($prop in 'emitStrings','emitPaths','emitEmbeddedData') { $extra.SetAttribute($prop,'true') }
[void]$config.resources.index.AppendChild($extra)
$config.Save("$root/config.xml")
& $makepri new /pr $maps /cf "$root/config.xml" /in Microsoft.WindowsTerminal /of "$stage/resources.pri" *> "$root/merge.log"
if ($LASTEXITCODE) { throw "Resource merge failed. See $root/merge.log" }
[void](New-Item -ItemType File -Path "$stage/.portable")
[void](New-Item -ItemType Directory -Path "$stage/settings")
$python=(Get-Command python.exe).Source
@{
    showTabsInTitlebar=$false
    alwaysShowTabs=$false
    firstWindowPreference='defaultProfile'
    'warning.confirmCloseAllTabs'=$true
    actions=@(@{id='User.LocalTab';command=@{action='newTab';tabTitle='ReopenedStrip';suppressApplicationTitle=$true;commandline=('"'+$python+'" -I -c "import time;time.sleep(30)"')}})
    keybindings=@(@{id='User.LocalTab';keys='f8'},@{id='Terminal.ClosePane';keys='f7'})
} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath "$stage/settings/settings.json" -Encoding utf8NoBOM
Get-Item "$stage/WindowsTerminal.exe","$stage/Microsoft.UI.Xaml.dll","$stage/resources.pri" | Select-Object Name,Length

