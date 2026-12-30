param([Parameter(Mandatory)][string]$Release,[Parameter(Mandatory)][string[]]$Packages)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath $Release).Path
$exe=Join-Path $root 'TitleLaunch.exe'
if(!(Test-Path -LiteralPath $exe -PathType Leaf)){throw 'Missing TitleLaunch.exe'}
$dir=Join-Path $root 'PackageLaunch'
$folder=(New-Object -ComObject Shell.Application).NameSpace('shell:AppsFolder')
$links=New-Object -ComObject WScript.Shell
$packagesHere=Get-AppxPackage
$entries=@(foreach($id in $Packages){
    if ($id.Length -gt 128 -or $id -cnotmatch '\A[A-Za-z0-9.-]+_[A-Za-z0-9]+![A-Za-z0-9.-]+\z'){throw "Invalid application ID $id"}
    $family,$key=$id.Split('!')
    $pkg=@($packagesHere|Where-Object PackageFamilyName -eq $family)
    if($pkg.Count -ne 1 -or $pkg[0].Status -ne 'Ok'){throw "Package not ready $id"}
    $manifest=Get-AppxPackageManifest -Package $pkg[0].PackageFullName
    $app=@($manifest.Package.Applications.Application|Where-Object Id -ceq $key)
    $item=$folder.ParseName($id)
    if($app.Count -ne 1 -or !$item -or $item.Path -cne $id -or $item.IsLink){throw "Unresolved shell identity $id"}
    $visual=$app[0].SelectSingleNode("*[local-name()='VisualElements']")
    if(!$visual -or $visual.GetAttribute('AppListEntry') -eq 'none'){throw "Hidden entry $id"}
    $base=[IO.Path]::GetFullPath($pkg[0].InstallLocation).TrimEnd('\')+'\'
    $relative=$app[0].GetAttribute('Executable')
    if(!$relative -or [IO.Path]::IsPathRooted($relative) -or [IO.Path]::GetExtension($relative) -ne '.exe'){throw "Invalid image $id"}
    $image=[IO.Path]::GetFullPath((Join-Path $base $relative))
    if(!$image.StartsWith($base,[StringComparison]::OrdinalIgnoreCase) -or !(Test-Path -LiteralPath $image -PathType Leaf)){throw "Missing package image $id"}
    $name=$item.Name
    if(!$name -or $name.IndexOfAny([IO.Path]::GetInvalidFileNameChars()) -ge 0 -or $name -match '[. ]$|^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(\.|$)'){throw "Invalid name $name"}
    $file=Join-Path $dir ($name+'.lnk')
    $arg='--package "'+$id+'"'
    if(Test-Path -LiteralPath $file){
        $cur=$links.CreateShortcut($file)
        if($cur.TargetPath -ne $exe -or $cur.Arguments -cne $arg -or $cur.WorkingDirectory -ne $root){throw "Unrelated shortcut $file"}
    }
    [pscustomobject]@{name=$name;appId=$id;package=$pkg[0].PackageFullName;image=$image;hash=(Get-FileHash -LiteralPath $image).Hash;file=$file;arguments=$arg}
})
if(@($entries|Group-Object name|Where-Object Count -gt 1).Count){throw 'Duplicate shell display name'}
[void][IO.Directory]::CreateDirectory($dir)
foreach($row in $entries){
    if(!(Test-Path -LiteralPath $row.file)){
        $link=$links.CreateShortcut($row.file)
        $link.TargetPath=$exe
        $link.WorkingDirectory=$root
        $link.Arguments=$row.arguments
        $link.Save()
    }
    $check=$links.CreateShortcut($row.file)
    if($check.TargetPath -ne $exe -or $check.Arguments -cne $row.arguments -or $check.WorkingDirectory -ne $root){throw "Bad entry $($row.file)"}
    $row
}
