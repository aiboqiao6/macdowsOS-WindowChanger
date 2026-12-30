param([string]$Build='../../out/title-layout-current-x64',[string]$Output='out/wpf-image-original1',
      [switch]$SharedGrid,[switch]$FirstPaint)
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/../.."
try {
    $records=(Get-Content out/framework-inventory-20261212/baml-image-dialogs.json -Raw|ConvertFrom-Json).records
    if($SharedGrid) {
        $records=Get-Content out/framework-inventory-20261212/directory-supplement/baml-delta.json -Raw |
            ConvertFrom-Json | Where-Object { $_.layout.properties.Name -contains 'CloseButton' } | Select-Object -First 1
        if(!$records){throw 'Missing shared-grid template'}
    }
    $release=(Resolve-Path "$Build/Release").Path
    $lib=Get-Content "$Build/runtime-Release.txt"|Where-Object {$_ -match '^MacdowsWpfManaged-[0-9a-f]+\.dll$'}
    $net="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319"
    $dest=(New-Item -ItemType Directory -Path $Output -Force).FullName
    Copy-Item "$release/$lib" $dest -Force
    foreach($rec in $records){
        $name=[IO.Path]::GetFileNameWithoutExtension($rec.file)
        if($SharedGrid){
            $digest='66253435273BCC902669B03987192BAC83C9F1469FA3A736CD41509C8A1B5450'
            $filter='^(mainwindow\.baml|close(white)?\.png|copy\.png|lenovo_logo\.png)$'
            $define='/define:SHARED_GRID'
        }elseif($name -eq 'OSD_Daemon'){
            $digest='43B3457593D4B401EC1B09C21FB07719183509BC599EE81528D97D9EF9CA7776'
            $filter='^f10pcmanager/(f10popwnd\.baml|promptbutton\.baml|resoures/ic_close_round_16_blank%201_(normal|hover|pressed)\.png)$'
            $define='/define:TEXT_TITLE'
        }elseif($name -eq 'uninst'){
            $digest='A378308170A08E75D1BAB3E6383F4E8AC329300460493DB8D377ECED0CB43439'
            $filter='^(mainwindow\.baml|language/zh-cn\.baml|roundbutton\.baml|resoures/btn_close_(normal|hover|press)@1\.5x\.png)$'
            $define='/define:ICON_TITLE'
        }else{throw 'Unexpected source'}
        if((Get-FileHash -LiteralPath $rec.file).Hash -ne $digest){throw 'Resource source changed'}
        $pe=[System.Reflection.PortableExecutable.PEReader]::new([IO.File]::OpenRead($rec.file))
        $file="$dest\$name.g.resources"
        $writer=[Resources.ResourceWriter]::new($file)
        $count=0
        try {
            $m=[System.Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($pe)
            $base=$pe.PEHeaders.CorHeader.ResourcesDirectory.RelativeVirtualAddress
            foreach($h in $m.ManifestResources){
                $res=$m.GetManifestResource($h)
                if($m.GetString($res.Name) -ne "$name.g.resources"){continue}
                $block=$pe.GetSectionData([int]($base+$res.Offset))
                $len=[BitConverter]::ToInt32([byte[]]$block.GetContent(0,4),0)
                $rd=[Resources.ResourceReader]::new([IO.MemoryStream]::new([byte[]]$block.GetContent(4,$len)))
                try {
                    $dict=$rd.GetEnumerator()
                    while($dict.MoveNext()){
                        $k=$dict.Key
                        if($k -notmatch $filter){continue}
                        $type=$null
                        $content=$null
                        $rd.GetResourceData($k,[ref]$type,[ref]$content)
                        $writer.AddResourceData($k,$type,$content)
                        $count++
                    }
                } finally {$rd.Dispose()}
            }
        } finally {$writer.Dispose();$pe.Dispose()}
        if($count -ne (5+[int]($name -eq "uninst"))){throw "$name resource count $count"}
        $exe="$dest\$name.exe"
        $target=if($FirstPaint){'/target:winexe'}else{'/target:exe'}
        & "$net/csc.exe" /nologo $define $target /platform:x64 "/out:$exe" "/resource:$file" "/r:$dest/$lib" /r:System.Xaml.dll `
            "/r:$net/WPF/PresentationFramework.dll" "/r:$net/WPF/PresentationCore.dll" "/r:$net/WPF/WindowsBase.dll" `
            "/r:$net/WPF/UIAutomationProvider.dll" "/r:$net/WPF/UIAutomationTypes.dll" "$PSScriptRoot\Host.cs"
        if($LASTEXITCODE){throw 'Host build failed'}
        if($FirstPaint) {
            & "$PSScriptRoot/../wpf-group-title/check.ps1" -Executable $exe -Build $Build -Component $rec.file
            continue
        }
        $log="$dest/$name-$lib.log"
        & "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 14000 --startup-desktop $exe *> $log
        $code=$LASTEXITCODE
        Get-Content $log
        if($code){throw "Host failed $code"}
    }
}finally{Pop-Location}

