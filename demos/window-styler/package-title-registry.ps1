# Validate manifests before either architecture is copied. Historical
# build folders may still contain retired caption adapters.
function Get-TitleRuntimePlan {
    param(
        [Parameter(Mandatory)][string]$taskBuild,
        [Parameter(Mandatory)][ValidateSet('x64','x86')][string]$taskArch,
        [ValidateSet('Debug','Release')][string]$Configuration='Release'
    )
    $registeredTitles = [Collections.Generic.List[string]]::new()
    $adapterPrefix = if ($taskArch -eq 'x64') { '' } else { 'x86/' }
    $suffix = $Configuration.ToLowerInvariant()
    $runtimeDirectory = Join-Path $taskBuild $Configuration
    $taskRuntimeFiles = @(Get-Content -LiteralPath (Join-Path $taskBuild "runtime-$Configuration.txt"))
    $taskBits = if ($taskArch -eq 'x64') { '64' } else { '32' }
    $taskHooks = @($taskRuntimeFiles | Where-Object { $_ -cmatch "^MacdowsStyleHook$taskBits-([a-f0-9]{12})-$suffix\.dll$" })
    $taskBridges = @($taskRuntimeFiles | Where-Object { $_ -cmatch "^MacdowsStartupBridge$taskBits-[a-f0-9]{12}-$suffix\.dll$" })
    if ($taskHooks.Count -ne 1 -or $taskBridges.Count -ne 1) {
        throw "Expected one hook and one startup bridge for $taskArch."
    }
    $taskRevision = $taskHooks[0].Split('-')[1]
    $taskPointerBytes = if ($taskArch -eq 'x64') { 8 } else { 4 }
    $taskProfiles = @{ '301' = "MacdowsMenuInline-$taskPointerBytes-$taskRevision\.dll"; '295' = "MacdowsMdiInline-$taskPointerBytes-$taskRevision\.dll"; '283' = "MacdowsFormsInline-$taskPointerBytes-$taskRevision\.dll"; '258' = "MacdowsWpfInline-$taskPointerBytes-$taskRevision\.dll" }
    $taskProfiles['298'] = "MacdowsMfcRibbon-$taskRevision\.dll"
    if ($taskArch -eq 'x64') {
        $taskProfiles['256'] = "MacdowsQtInline64-$taskRevision\.dll"
        $taskProfiles['257'] = "MacdowsQtQuickInline64-$taskRevision\.dll"
        $taskProfiles['284'] = "MacdowsQtInline64-5\.15\.2-$taskRevision\.dll"
        $taskProfiles['266'] = "MacdowsWinUI3Inline-$taskRevision\.dll"
        $taskProfiles['262'] = "MacdowsUwpInset-$taskRevision\.dll"
        $taskProfiles['263'] = "MacdowsApplicationFrameInline-$taskRevision\.dll"
        $taskProfiles['296'] = "MacdowsIslandInline-$taskRevision\.dll"
        $taskProfiles['297'] = "MacdowsNetUIDocument-$taskRevision\.dll"
        $taskProfiles['299'] = "MacdowsDuiShared-$taskRevision\.dll"
        $taskProfiles['280'] = "MacdowsAvaloniaInline-[a-f0-9]{12}-$suffix\.dll"
        $taskProfiles['282'] = "MacdowsVisualStudioTitle-[a-f0-9]{12}-$suffix\.dll"
    } else {
        $taskProfiles['300'] = "MacdowsGfSplit-$taskRevision\.dll"
    }

    $taskRegistry = @(Get-Content -LiteralPath (Join-Path $runtimeDirectory 'adapters.ini'))
    $taskSections = @($taskRegistry | Where-Object { $_.StartsWith('[') })
    $taskHookLine = @($taskRegistry | Where-Object { $_ -cmatch '^StyleHook=' })
    if ($taskHookLine.Count -and ($taskHookLine.Count -ne 1 -or $taskHookLine[0] -cne "StyleHook=$($taskHooks[0])")) {
        throw "StyleHook does not match the $taskArch runtime manifest."
    }
    $taskIdLine = @($taskRegistry | Where-Object { $_ -cmatch '^Ids=' })
    if ($taskIdLine.Count -ne 1) { throw "Expected an adapter ID list for $taskArch." }
    $taskIds = @($taskIdLine[0].Substring(4).Trim(',').Split(',', [StringSplitOptions]::RemoveEmptyEntries))
    $taskExpectedSections = @('[Adapters]') + @($taskIds | ForEach-Object { "[Adapter$_]" })
    if (($taskSections -join ',') -cne ($taskExpectedSections -join ',') -or
        @($taskIds | Sort-Object -Unique).Count -ne $taskIds.Count) {
        throw "Unexpected adapter sections or duplicate IDs in the $taskArch build."
    }
    $taskAdapterFiles = @()
    $taskQtVersions = [hashtable]::new()
    foreach ($taskId in $taskIds) {
        if (-not $taskProfiles.ContainsKey($taskId)) { throw "Unknown $taskArch adapter $taskId." }
        $taskSectionIndex = [array]::IndexOf($taskRegistry, "[Adapter$taskId]")
        $taskSection = @()
        for ($taskIndex = $taskSectionIndex + 1; $taskIndex -lt $taskRegistry.Count; $taskIndex++) {
            if ($taskRegistry[$taskIndex].StartsWith('[')) { break }
            $taskSection += $taskRegistry[$taskIndex]
        }
        if ((($taskSection -cmatch '^ExistingTitle=') -join ',') -cne 'ExistingTitle=1') {
            throw "Adapter $taskId on $taskArch must use the original title layout."
        }
        if ((($taskSection -cmatch '^RetryBeforeShow=') -join ',') -cne 'RetryBeforeShow=1') {
            throw "Title adapter $taskId on $taskArch is missing the one-shot before-show check."
        }
        $taskFileLine = @($taskSection | Where-Object { $_ -cmatch '^File=' })
        if ($taskFileLine.Count -ne 1 -or $taskFileLine[0] -cnotmatch ('^File=' + $taskProfiles[$taskId] + '$')) {
            throw "Invalid $taskArch adapter file for ID $taskId."
        }
        if ($taskId -eq '300') {
            foreach ($expected in 'Framework=txgui','Class=TXGuiFoundation','RequiredModules=GF.dll,Common.dll,comctl32.dll','ModuleCodeView=D262C6B9151B474885A4AF86943CFC6318') {
                $prefix = $expected.Split('=')[0] + '='
                if ((($taskSection | Where-Object { $_.StartsWith($prefix) }) -join ',') -cne $expected) {
                    throw "Unexpected GF split title guard for $prefix"
                }
            }
        }
        if ($taskId -eq '299') {
            foreach ($expected in 'Framework=duilib','AnyWindow=1','RequiredModules=DuiLib.dll,comctl32.dll','ModuleCodeView=237DB01472ED4E13997EB131B26CA2F01') {
                $prefix = $expected.Split('=')[0] + '='
                if ((($taskSection | Where-Object { $_.StartsWith($prefix) }) -join ',') -cne $expected) {
                    throw "Unexpected shared DuiLib guard for $prefix"
                }
            }
        }
        if ($taskId -eq '298') {
            foreach ($expected in 'Framework=mfc','ClassPrefix=Afx:','ChildClass=Afx:RibbonBar:','RequiredModules=mfc140u.dll,comctl32.dll') {
                $prefix = $expected.Split('=')[0] + '='
                if ((($taskSection | Where-Object { $_.StartsWith($prefix) }) -join ',') -cne $expected) {
                    throw "Unexpected MFC Ribbon guard for $prefix"
                }
            }
        }
        if ($taskId -eq '297') {
            foreach ($expected in 'Framework=netui','ChildClass=NetUIHWND','RequiredModules=mso40uiwin32client.dll,mso98win32client.dll,mso.dll') {
                if ($taskSection -cnotcontains $expected) { throw "Missing NetUI guard $expected" }
            }
        }
        if ($taskId -in '262','263') {
            $conditions = if ($taskId -eq '262') {
                'Class=Windows.UI.Core.CoreWindow','RequiredProperty=Macdows.WindowStyler.EmbeddedFrame.v11','RequiredModules=Windows.UI.Xaml.dll'
            } else {
                'Class=ApplicationFrameWindow','ChildClass=ApplicationFrameTitleBarWindow','RequiredModules=ApplicationFrame.dll','ModuleCodeView=364A364E553DE50F96EA7A71CEA2E6761'
            }
            foreach ($expected in $conditions) {
                if ($expected -cnotin $taskSection) { throw "Invalid Settings adapter $taskId missing $expected" }
            }
        }
        if ($taskId -eq '296') {
            foreach ($expected in 'Framework=winui','ChildClass=Windows.UI.Composition.DesktopWindowContentBridge','RequiredModules=Windows.UI.Xaml.dll,comctl32.dll') {
                if ($taskSection -cnotcontains $expected) { throw "Missing Desktop XAML guard $expected" }
            }
        }
        if ($taskId -eq '301') {
            foreach ($expected in 'Framework=win32menu','AnyWindow=1','RequiredModules=user32.dll,comctl32.dll','RetryBeforeShow=1') {
                if ($taskSection -cnotcontains $expected) { throw "Missing native menu guard $expected" }
            }
        }
        if ($taskId -eq '295') {
            foreach ($expected in 'Framework=win32mdi','ChildClass=MDIClient','RequiredModules=user32.dll,comctl32.dll') {
                if (($taskSection -ccontains $expected) -eq $false) { throw "Missing MDI guard $expected" }
            }
        }
        if ($taskId -eq '284') {
            foreach ($expected in 'Framework=qt','ClassPrefix=Qt5152QWindow','QtVersion=5.15.2','QtCompatiblePatch=5.15.19','RequiredModules=Qt5Core.dll,Qt5Gui.dll,Qt5Widgets.dll') {
                $prefix = $expected.Split('=')[0] + '='
                if ((($taskSection | Where-Object { $_.StartsWith($prefix) }) -join ',') -cne $expected) {
                    throw "Unexpected Qt 5 Widgets guard for $prefix"
                }
            }
        }
        $taskAdapterFile = $taskFileLine[0].Substring(5)
        $taskAdapterFiles += $taskAdapterFile
        $registeredTitles.Add($adapterPrefix + $taskAdapterFile)
        $taskVariants = @($taskSection | Where-Object { $_ -cmatch '^QtMinGWFile=' })
        if ($taskVariants.Count) {
            $expected = $taskAdapterFile.Replace("Inline64-", "MinGWInline64-")
            if ($taskVariants.Count -ne 1 -or $taskId -notin @("256", "257") -or
                $taskVariants[0] -cne "QtMinGWFile=$expected") {
                throw "Unexpected Qt ABI variant in adapter $taskId."
            }
            $taskAdapterFiles += $expected
            $registeredTitles.Add($adapterPrefix + $expected)
        }
        $taskMsvcLines = @($taskSection | Where-Object { $_ -cmatch '^QtMsvcVersions=' })
        if ($taskMsvcLines.Count) {
            if ($taskMsvcLines.Count -ne 1 -or $taskArch -ne 'x64' -or $taskId -notin @("256", "257") -or
                $taskMsvcLines[0] -cnotmatch '^QtMsvcVersions=6\.[0-9]+\.[0-9]+(,6\.[0-9]+\.[0-9]+)*$') {
                throw "Invalid Qt MSVC version list for $taskId."
            }
            $taskQtVersions[$taskId] = $taskMsvcLines[0].Split('=')[1]
            $versions = $taskQtVersions[$taskId].Split(',')
            if (@($versions | Sort-Object -Unique).Count -ne $versions.Count) { throw "Duplicate Qt version for $taskId." }
            foreach ($version in $versions) {
                if ($taskSection -contains "QtVersion=$version") { throw "Repeated main Qt kit for $taskId." }
                $variant = $taskAdapterFile.Replace('Inline64-', "Inline64-$version-")
                $taskAdapterFiles += $variant
                $registeredTitles.Add($adapterPrefix + $variant)
            }
        }
        if ($taskId -eq '295' -and $taskRuntimeFiles -ccontains "MacdowsMfcMdi-$taskPointerBytes-$taskRevision.dll") {
            $taskAdapterFiles += "MacdowsMfcMdi-$taskPointerBytes-$taskRevision.dll"
        }
        if ($taskId -eq '258') {
            $taskAdapterFiles += "MacdowsWpfManaged-$taskRevision.dll", "MacdowsWpfCore-$taskRevision.dll"
        } elseif ($taskId -eq '283') {
            $taskAdapterFiles += "MacdowsFormsCore-$taskRevision.dll", "MacdowsFormsManaged-$taskRevision.dll"
        } elseif ($taskId -eq '280') {
            $avaloniaRevision = $taskAdapterFile.Split('-')[1]
            $taskAdapterFiles += "MacdowsAvaloniaBridge-$avaloniaRevision.dll", "MacdowsAvaloniaBridge-$avaloniaRevision.runtimeconfig.json", "MacdowsAvaloniaTree-$avaloniaRevision.dll"
        } elseif ($taskId -eq '282') {
            $taskVisualStudioRevision = $taskAdapterFile.Split('-')[1]
            $taskAdapterFiles += "MacdowsVsTitle-$taskVisualStudioRevision.dll", "MacdowsVsTitleCore-$taskVisualStudioRevision.dll"
        }
    }
    if ($taskQtVersions['256'] -cne $taskQtVersions['257']) { throw "Unpaired Qt Widgets and Qt Quick versions." }
    $taskAdapterFiles += "MacdowsDesktop-$taskRevision.runtimeconfig.json"
    $taskExpectedRuntime = @($taskHooks + $taskBridges + $taskAdapterFiles | Sort-Object -Unique)
    if ((($taskRuntimeFiles | Sort-Object) -join ',') -cne ($taskExpectedRuntime -join ',')) {
        throw "Unexpected files in the $taskArch runtime manifest."
    }
    [pscustomobject]@{
        Directory = $runtimeDirectory
        Runtime = $taskExpectedRuntime
        Ids = [int[]]$taskIds
        Registered = $registeredTitles.ToArray()
    }
}

# Windows PowerShell spawned by a pwsh build can inherit a module path
# without the Windows PowerShell Get-FileHash function.
function Get-TitleRuntimeHash([string]$Path) {
    $stream = [IO.File]::OpenRead($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path))
    try {
        $sha = [Security.Cryptography.SHA256]::Create()
        try { return [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '') }
        finally { $sha.Dispose() }
    } finally { $stream.Dispose() }
}

# A developer can also keep personal files in the peer folder. Only retire
# entries still identical to a file that our previous build put there.
function Remove-TitleRuntimeCopies {
    param([string]$Destination, [hashtable]$Keep = @{})
    $manifest = "$Destination.files"
    if (!(Test-Path -LiteralPath $manifest -PathType Leaf)) { return }
    if ((Test-Path -LiteralPath $Destination) -and
        ((Get-Item -LiteralPath $Destination).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Refusing to clean linked runtime folder $Destination"
    }
    foreach ($entry in Get-Content -LiteralPath $manifest) {
        if ($entry -notmatch '^([A-F0-9]{64}) ([a-z0-9_.-]+\.(dll|exe|json|ini))$') { continue }
        $hash = $Matches[1]
        $name = $Matches[2]
        if ($Keep.ContainsKey($name)) { continue }
        $path = Join-Path $Destination $name
        if ((Test-Path -LiteralPath $path -PathType Leaf) -and (Get-TitleRuntimeHash $path) -eq $hash) {
            Remove-Item -LiteralPath $path -ErrorAction Stop
        }
    }
    if (!$Keep.Count) { Remove-Item -LiteralPath $manifest -ErrorAction Stop }
}

# Both distributions use the same validated plan and app-local CRT.
function Copy-TitleRuntime {
    param($Plan, [ValidateSet('x64','x86')] [string]$Architecture, [string]$Destination, [switch]$Incremental)
    $taskVswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $taskInstallation = & $taskVswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $taskInstallation) { throw 'Visual Studio C++ runtime directory was not found.' }
    [void](New-Item -ItemType Directory -Path $Destination -Force)
    $taskRelease = $Plan.Directory
    $copies = @{}
    # A VS rebuild can leave the unchanged peer running. Publish the
    # registry last so its versioned modules exist before it becomes visible.
    function Copy-RuntimeFile([string]$Source) {
        $leaf = Split-Path $Source -Leaf
        $target = Join-Path $Destination $leaf
        if ($Incremental) {
            $copies[$leaf] = Get-TitleRuntimeHash $Source
            if ((Test-Path -LiteralPath $target -PathType Leaf) -and
                $copies[$leaf] -eq (Get-TitleRuntimeHash $target)) { return }
        }
        Copy-Item -LiteralPath $Source -Destination $target -Force
    }
    $taskRedist = Join-Path $taskInstallation 'VC\Redist\MSVC'
    $taskRuntime = $null
    foreach ($taskVersion in (Get-ChildItem -LiteralPath $taskRedist -Directory | Where-Object { $_.Name -match '^\d+\.\d+\.\d+$' } | Sort-Object { [version]$_.Name } -Descending)) {
        $taskCandidate = Join-Path $taskVersion.FullName "$Architecture\Microsoft.VC143.CRT"
        if (Test-Path -LiteralPath $taskCandidate) { $taskRuntime = $taskCandidate; break }
    }
    if (-not $taskRuntime) { throw "C++ runtime missing for $Architecture" }
    Get-ChildItem -LiteralPath $taskRuntime -File -Filter '*.dll' |
        ForEach-Object { Copy-RuntimeFile $_.FullName }
    foreach ($taskFile in (@('WindowStyler.exe', 'WindowStyleHost.exe', 'WindowInjector.exe') +
            $Plan.Runtime + @('adapters.ini'))) {
        Copy-RuntimeFile (Join-Path $taskRelease $taskFile)
    }
    if ($Incremental) {
        Remove-TitleRuntimeCopies $Destination $copies
        $copies.Keys | Sort-Object | ForEach-Object { "$($copies[$_]) $_" } |
            Set-Content -LiteralPath "$Destination.files" -Encoding Ascii
    }
}
