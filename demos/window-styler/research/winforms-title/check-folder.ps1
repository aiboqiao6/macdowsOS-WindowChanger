param(
    [string]$Build='../../out/title-layout-current-x64',
    [string]$Source='C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/Extensions/Microsoft/SQLDB/DAC'
)
# Private runtime copy. The empty input only enables the folder prompt.
# Do not submit the form or invoke its package extraction worker.
$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $bin=(Resolve-Path "$Build/Release").Path
    $work=(New-Item -ItemType Directory -Path ("out/forms-folder-"+(Get-Date -Format 'yyyyMMdd-HHmmssfff'))).FullName
    $work
    $app=(New-Item -ItemType Directory "$work/app").FullName
    $exe="$app/DacUnpack.exe"
    $pack=@('DacUnpack.exe','System.Resources.Extensions.dll','System.Memory.dll','System.Buffers.dll',
            'System.Numerics.Vectors.dll','System.Runtime.CompilerServices.Unsafe.dll')
    foreach($file in $pack) {
        Copy-Item -LiteralPath "$Source/$file" -Destination $app
        if ((Get-FileHash "$Source/$file").Hash -ne (Get-FileHash "$app/$file").Hash) { throw "Copy mismatch $file" }
    }
    Get-FileHash "$app/*" | Select-Object @{n='File';e={Split-Path $_.Path -Leaf}},Hash | ConvertTo-Json | Set-Content "$work/files.json"
    $redirects=foreach($name in 'System.Memory','System.Runtime.CompilerServices.Unsafe') {
        $id=[Reflection.AssemblyName]::GetAssemblyName("$app/$name.dll")
        $token=[Convert]::ToHexString($id.GetPublicKeyToken()).ToLowerInvariant()
        $version=$id.Version.ToString()
        "<dependentAssembly><assemblyIdentity name='$name' publicKeyToken='$token' culture='neutral'/><bindingRedirect oldVersion='0.0.0.0-$version' newVersion='$version'/></dependentAssembly>"
    }
    "<configuration><runtime><assemblyBinding xmlns='urn:schemas-microsoft-com:asm.v1'>$redirects</assemblyBinding></runtime></configuration>" | Set-Content "$exe.config" -Encoding utf8
    $file=(New-Item -ItemType File "$work/Empty.dacpac").FullName
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 20000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --sample-profile "$work/profile" --observe-ms 2100 --restoration-snapshots --layout-buttons "$work/layout" Folder $exe ('"'+$file+'"') *> "$work/desktop.log"
    $rc=$LASTEXITCODE
    Select-String "$work/desktop.log" -Pattern 'eligible=1|system-menu-layout|restored=|exitedAfterClose|failures=|child-exit=|window-type;'|ForEach-Object {$_.Line}
    if ($rc -or !(Select-String "$work/desktop.log" -Pattern 'class=WindowsForms10.*ownedAtShowNotification=1 .*originalLayoutReady=1') -or
        (Test-Path "$work/Empty") -or (Get-Item $file).Length) { throw 'Folder prompt was not verified' }
    function Read-FieldTree([string]$phase) {
        $paths=@(Get-ChildItem "$work/layout/$phase" -Filter '*.json')
        if ($paths.Count -ne 1) { throw "Unexpected window count at $phase" }
        $tree=Get-Content $paths[0].FullName -Raw | ConvertFrom-Json
        if ($tree.hr -or $tree.navigationFailures -or $tree.exhausted) { throw "Incomplete tree at $phase" }
        $rows=@($tree.elements | Where-Object framework -eq 'WinForm')
        if (@($rows | Where-Object controlType -eq 50000).Count -ne 3 -or
            @($rows | Where-Object controlType -eq 50004).Count -ne 1) { throw "Missing body at $phase" }
        $ordinals=@{'0'=0}
        foreach ($row in $rows) {
            $ordinals[[string]$row.id]=$ordinals.Count
            if (!$ordinals.ContainsKey([string]$row.parent)) { throw "Unknown parent at $phase" }
            '{0} {1} {2} {3}' -f $ordinals[[string]$row.parent], $row.controlType, $row.class, $row.enabled
        }
    }
    $before=Read-FieldTree attached
    $after=Read-FieldTree restored
    if (($before -join '|') -ne ($after -join '|') -or
        !(Select-String "$work/desktop.log" -Pattern 'originalsVisible=0 originalsEnabled=0 count=2 .*item=61344/.+ item=61347/') -or
        !(Select-String "$work/desktop.log" -Pattern 'restored=1 aliveOwned=1')) {throw 'Title or body mismatch'}
    "PASS $($before.Count) WinForms nodes retained" | Tee-Object -FilePath "$work/verified.log"
} finally { Pop-Location }
