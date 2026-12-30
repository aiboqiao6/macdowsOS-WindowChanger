param([switch]$Maximized,[Parameter(Mandatory)][string]$Source,[Parameter(Mandatory)][string]$Output,
    [string]$Build='../../out/title-layout-current-x64',[string]$Reader='out/burn-managed/bin/ReadLayout/release')
$ErrorActionPreference='Stop'
$path=(Resolve-Path "$Source/Universal x86 Tuning Utility.dll").Path
$kit=(Resolve-Path "$Source/Wpf.Ui.dll").Path
if((Get-FileHash $path).Hash -ne '481A6B426F1109F3E2A57A3CBE892ED020589E085B699503E0C1A4BB04F1D7B7' -or
   (Get-FileHash $kit).Hash -ne 'C1B8A4AC3F10A9BD7131C0874940E922F5CEF5E408EBB3930A2210D9BD900FA9'){throw 'Unreviewed source'}
$dir=(New-Item -ItemType Directory -Path $Output).FullName
Copy-Item "$PSScriptRoot/*.cs","$PSScriptRoot/*.csproj" $dir
foreach ($file in 'ICSharpCode.Decompiler.dll','ICSharpCode.BamlDecompiler.dll'){Add-Type -Path "$Reader/$file"}
$pe=[System.Reflection.PortableExecutable.PEReader]::new([IO.File]::OpenRead($path))
$m=[System.Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($pe)
$x=[ICSharpCode.BamlDecompiler.XamlDecompiler]::new($path,[ICSharpCode.BamlDecompiler.BamlDecompilerSettings]@{ThrowOnAssemblyResolveErrors=$false})
foreach($h in $m.ManifestResources){$r=$m.GetManifestResource($h);if($m.GetString($r.Name) -notlike '*.g.resources'){continue}
$b=$pe.GetSectionData([int]($pe.PEHeaders.CorHeader.ResourcesDirectory.RelativeVirtualAddress+$r.Offset)).GetReader()
$rr=[Resources.ResourceReader]::new([IO.MemoryStream]::new($b.ReadBytes($b.ReadInt32())))
foreach($e in $rr.GetEnumerator()){
    if($e.Key -eq 'views/windows/mainwindow.baml'){$doc=$x.Decompile($e.Value).Xaml}
    if($e.Key -eq 'assets/applicationicon-256.png'){$stream=[IO.File]::Create("$dir/icon.png");try{$e.Value.CopyTo($stream)}finally{$stream.Dispose()}}
}}
$pe.Dispose()
$root=$doc.Root
foreach($a in @($root.Attributes() | Where-Object {$_.Name.LocalName -in 'Class','StateChanged','Closing','Loaded','local','pages'})){$a.Remove()}
$grid=$root.Element($root.GetDefaultNamespace()+'Grid')
$grid.Element($root.GetDefaultNamespace()+'Grid').Remove()
$ui=$root.Name.Namespace
$title=$grid.Element($ui+'TitleBar')
$title.Element($ui+'TitleBar.Tray').Remove()
$title.SetAttributeValue('Icon', ([uri]"$dir/icon.png").AbsoluteUri)
$doc.Save("$dir/Title.xaml")
dotnet build "$dir/WpfUiSample.csproj" -c Release -p:UseWindowsForms=true "-p:UiKit=$kit" -o "$dir/bin" > "$dir/build.log"
if($LASTEXITCODE){Get-Content "$dir/build.log";throw 'build'}
$adapter=(Select-String '^MacdowsWpfCore-' "$Build/runtime-Release.txt").Line
$bin=(Resolve-Path "$Build/Release").Path
$options = @('--resource-title')
if ($Maximized) { $options += '--maximized' }
& "$bin/IsolatedDesktopRunner.exe"  --inactive --timeout-ms 14000 --startup-desktop "$dir/bin/WpfUiSample.exe" "$bin/$adapter" @options *> "$dir/check.log"
Get-Content "$dir/check.log"
if($LASTEXITCODE -or !(Select-String '^PASS resource' "$dir/check.log")){throw 'Resource checks failed'}
