param([Parameter(Mandatory)][string]$Release,[string[]]$Links=@(),[hashtable]$WindowImages=@{},[string[]]$Applications=@(),[string[]]$Packages=@())
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath $Release).Path
if(!(Test-Path -LiteralPath "$root/WindowChanger/WindowStyler.exe")){throw 'Missing local controller'}
$exe=Join-Path $root 'TitleLaunch.exe'
$compiler=Join-Path $env:SystemRoot 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
& $compiler /nologo /target:winexe /platform:x64 /optimize+ "/out:$exe" "$PSScriptRoot\title-launch.cs"
if($LASTEXITCODE){throw 'Launcher build failed'}
$shell=New-Object -ComObject WScript.Shell
$dir=Join-Path $root 'Launch'
[void][System.IO.Directory]::CreateDirectory($dir)
foreach($item in $Links){
    $source=(Resolve-Path -LiteralPath $item).Path
    if([IO.Path]::GetExtension($source) -ne '.lnk'){throw 'Expected a shortcut'}
    $s=$shell.CreateShortcut($source)
    $targetPath=$s.TargetPath
    $cache=(Join-Path $env:SystemRoot 'Installer')+'\'
    if ($targetPath -and $targetPath.StartsWith($cache,[StringComparison]::OrdinalIgnoreCase)) {
        # Read only local component registration, never invoke MSI repair.
        $installer=New-Object -ComObject WindowsInstaller.Installer
        $record=$installer.ShortcutTarget($source)
        $targetPath=$installer.ComponentPath($record.StringData(1),$record.StringData(3))
        if (!$targetPath -or [IO.Path]::GetExtension($targetPath) -ne '.exe' -or
            ![IO.Path]::IsPathRooted($targetPath) -or ([uri]$targetPath).IsUnc) {throw "Missing local component $source"}
    }
    $console=$targetPath -and [IO.Path]::GetExtension($targetPath) -eq '.msc' -and
        [IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($targetPath)) -eq [Environment]::SystemDirectory
    $helpLink=$targetPath -and [IO.Path]::GetExtension($targetPath) -eq '.chm' -and
        [IO.Path]::IsPathRooted($targetPath) -and !([uri]$targetPath).IsUnc
    $document=$console -or $helpLink
    if($document -and $WindowImages.ContainsKey($source)){throw "Document link cannot specify a different host"}
    if(!$targetPath){
        $explorer=New-Object -ComObject Shell.Application
        $item=$explorer.NameSpace([IO.Path]::GetDirectoryName($source)).ParseName([IO.Path]::GetFileName($source))
        $parsing=$item.ExtendedProperty('System.Link.TargetParsingPath')
        if($parsing -notmatch '^shell:.*\\[^\\!]+![^\\!]+$'){
            # Use exactly the launcher's namespace checks, including the local Programs roots.
            & $exe --check-namespace $source | Out-Null
            if($LASTEXITCODE){throw "Missing app identity $source"}
        }
    }elseif($targetPath -eq $exe -or (!$document -and [IO.Path]::GetExtension($targetPath) -ne '.exe') -or !(Test-Path -LiteralPath $targetPath -PathType Leaf)){throw "Invalid target $source"}
    $path=Join-Path $dir ([IO.Path]::GetFileName($source))
    $link=$shell.CreateShortcut($path)
    $arg='"'+$source+'"'
    # Some launchers start a same-name UI in a numbered subdirectory.
    # Bind only an unambiguous, existing child executable at generation time.
    if (!$document -and $targetPath -and !$WindowImages.ContainsKey($source)) {
        $base=[IO.Path]::GetDirectoryName($targetPath)
        $leaf=[IO.Path]::GetFileName($targetPath)
        $matchesUI=@(Get-ChildItem -LiteralPath $base -Directory -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -match '^([0-9]+\.){1,3}[0-9]+$' -and !($_.Attributes -band [IO.FileAttributes]::ReparsePoint) } |
            ForEach-Object { Join-Path $_.FullName $leaf } |
            Where-Object { Test-Path -LiteralPath $_ -PathType Leaf })
        if ($matchesUI.Count -eq 1) { $WindowImages[$source]=$matchesUI[0] }
    }
    if ($WindowImages.ContainsKey($source)) {
        if (!$targetPath) {throw "A packaged link has no portable directory"}
        $image=(Resolve-Path -LiteralPath $WindowImages[$source]).Path
        $folder=[IO.Path]::GetDirectoryName($targetPath).TrimEnd([char]92)+[char]92
        if ([IO.Path]::GetExtension($image) -ne '.exe' -or !(Test-Path -LiteralPath $image -PathType Leaf) -or
            !$image.StartsWith($folder,[StringComparison]::OrdinalIgnoreCase)){throw "Unexpected window image $image"}
        $arg='--via '+$arg+' "'+$image+'"'
    }
    if((Test-Path -LiteralPath $path) -and ($link.TargetPath -ne $exe -or $link.Arguments -ne $arg)){throw "Unrelated shortcut $path"}
    $link.TargetPath=$exe
    $link.Arguments=$arg
    $link.WorkingDirectory=$root
    $link.IconLocation=if($s.IconLocation -and !$s.IconLocation.StartsWith(',')){$s.IconLocation}elseif($targetPath){$targetPath+',0'}else{$source+',0'}
    $link.Description='启动原快捷方式并请求一次标题栏适配'
    $link.Save()
    $back=$shell.CreateShortcut($path)
    if($back.TargetPath -ne $exe -or $back.Arguments -ne $arg){throw "Bad entry $path"}
    $path
}


function Write-TitleEntry([string]$Name,[string]$Arguments,[string]$Icon) {
    if (!$Name -or $Name.IndexOfAny([IO.Path]::GetInvalidFileNameChars()) -ge 0) { throw "Invalid entry name $Name" }
    $file=Join-Path $dir ($Name+'.lnk')
    $entry=$shell.CreateShortcut($file)
    if ((Test-Path -LiteralPath $file) -and ($entry.TargetPath -ne $exe -or $entry.Arguments -ne $Arguments)) {
        throw "Unrelated shortcut $file"
    }
    $entry.TargetPath=$exe
    $entry.Arguments=$Arguments
    $entry.WorkingDirectory=$root
    if ($Icon) {$entry.IconLocation=$Icon+',0'}
    $entry.Description='启动应用并请求一次标题栏适配'
    $entry.Save()
    $check=$shell.CreateShortcut($file)
    if ($check.TargetPath -ne $exe -or $check.Arguments -ne $Arguments) {throw "Bad entry $file"}
    $file
}
foreach ($item in $Applications) {
    $path=(Resolve-Path -LiteralPath $item).Path
    if ($path -eq $exe -or [IO.Path]::GetExtension($path) -ne '.exe' -or !(Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "Invalid application $path"
    }
    Write-TitleEntry ([IO.Path]::GetFileNameWithoutExtension($path)) ('"'+$path+'"') $path
}
if ($Packages.Count) {
    $registered=Get-StartApps
    foreach ($id in $Packages) {
        $app=@($registered | Where-Object AppID -eq $id)
        if ($app.Count -ne 1 -or $id.Length -gt 128 -or $id -notmatch '\A[A-Za-z0-9.-]+_[A-Za-z0-9]+![A-Za-z0-9.-]+\z') {
            throw "Invalid package identity $id"
        }
        Write-TitleEntry $app[0].Name ('--package "'+$id+'"') ''
    }
}
