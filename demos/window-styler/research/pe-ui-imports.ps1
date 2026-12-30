# Read only dependency names from the two PE directories. A GUI-subsystem
# stub or a USER32 import by itself says nothing about the window's layout.
function Get-UiImports([Reflection.PortableExecutable.PEReader]$Reader) {
    $pe = $Reader.PEHeaders.PEHeader
    if (!$pe) { return }
    foreach ($delayed in $false, $true) {
        $table = if ($delayed) { $pe.DelayImportTableDirectory } else { $pe.ImportTableDirectory }
        $stride = if ($delayed) { 32 } else { 20 }
        if ($table.RelativeVirtualAddress -le 0 -or $table.Size -lt $stride) { continue }
        $block = $Reader.GetSectionData($table.RelativeVirtualAddress)
        $limit = [Math]::Min($block.Length, $table.Size)
        for ($offset = 0; $offset + $stride -le $limit; $offset += $stride) {
            $descriptor = $block.GetReader($offset, $stride)
            if (!$delayed) { $descriptor.Offset = 12 }
            elseif (($descriptor.ReadUInt32() -band 1) -eq 0) {
                # The legacy VA form is not relative to the image, skip it.
                if ($descriptor.ReadUInt32() -eq 0) { break }
                continue
            }
            $nameRva = $descriptor.ReadInt32()
            if ($nameRva -eq 0) { break }
            if ($nameRva -lt 0) { continue }
            $data = $Reader.GetSectionData($nameRva)
            if (!$data.Length) { continue }
            $name = $data.GetReader(0, [Math]::Min($data.Length, 512))
            $length = $name.IndexOf(0)
            if ($length -le 0) { continue }
            $library = $name.ReadUTF8($length)
            $family = switch -Regex ($library) {
                '^Qt[456]Widgets(d)?\.dll$' { 'Qt Widgets' }
                '^Qt[56]Quick(d)?\.dll$' { 'Qt Quick' }
                '^mfc\d+u?d?\.dll$' { 'MFC' }
                '^BCG(CBPro|P).*\.dll$' { 'BCG' }
                '^duilib(d)?\.dll$' { 'DuiLib' }
                '^dui70\.dll$' { 'DirectUI' }
                '^netui\w*\.dll$' { 'NetUI' }
                '^(Windows\.UI\.Xaml|Windows\.UI\.Xaml\.Host)\.dll$' { 'Windows XAML' }
                '^Microsoft\.(UI\.Xaml|WinUI)\.dll$' { 'WinUI 3' }
                '^Microsoft\.WindowsAppRuntime.*\.dll$' { 'Windows App SDK' }
                '^(WebView2Loader|Microsoft\.Web\.WebView2\.Core)\.dll$' { 'WebView2' }
                '^flutter_windows\.dll$' { 'Flutter' }
                '^libcef\.dll$' { 'CEF' }
                '^(chrome|msedge)\.dll$' { 'Chromium' }
                '^tk\d+t?\.dll$' { 'Tk' }
                '^jvm\.dll$' { 'Java runtime' }
                '^libgtk-\d.*\.dll$' { 'GTK' }
                '^(vcl|vclwinx)\d+\.bpl$' { 'VCL' }
                '^wxmsw.*\.dll$' { 'wxWidgets' }
                '^(comctl32|dwmapi|user32|uxtheme)\.dll$' { 'Win32 API' }
            }
            if ($family) {
                [pscustomobject]@{ library = $library; family = $family; delayed = $delayed }
            }
        }
    }
}

function Read-ImageMetadata([string]$Path) {
    $stream = $null
    $reader = $null
    try {
        $stream = [IO.File]::Open($Path, 'Open', 'Read', [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
        $reader = [System.Reflection.PortableExecutable.PEReader]::new($stream)
        $headers = $reader.PEHeaders
        $families = @()
        if ($reader.HasMetadata) {
            $metadata = [System.Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($reader)
            $families = @(foreach ($reference in $metadata.AssemblyReferences) {
                $name = $metadata.GetString($metadata.GetAssemblyReference($reference).Name)
                switch -Regex ($name) {
                    '^Wpf\.Ui$' { 'Wpf.Ui' }
                    '^PresentationFramework(\.|$)' { 'WPF' }
                    '^System\.Windows\.Forms$' { 'Windows Forms' }
                    '^(Fluent)?Avalonia(\.|$)' { 'Avalonia' }
                    '^Microsoft\.Web\.WebView2\.' { 'WebView2' }
                    '^Microsoft\.(WinUI|UI\.Xaml)(\.|$)' { 'WinUI 3' }
                    '^Microsoft\.Maui\.' { 'MAUI' }
                }
            })
        }
        [pscustomobject]@{
            machine = [string]$headers.CoffHeader.Machine
            subsystem = if ($headers.PEHeader) { [string]$headers.PEHeader.Subsystem } else { 'NoPEHeader' }
            managed = $reader.HasMetadata
            frameworks = @($families | Sort-Object -Unique)
            imports = @(Get-UiImports $reader)
        }
    }
    finally {
        if ($reader) { $reader.Dispose() }
        if ($stream) { $stream.Dispose() }
    }
}
