#requires -Version 7.5
# Inventory roles only. No target assembly is loaded, and no path selects an adapter.
[CmdletBinding(DefaultParameterSetName='Initial')]
param([Parameter(Mandatory)][string]$Folder,
      [Parameter(Mandatory,ParameterSetName='Initial')][string]$OutputDirectory,
      [Parameter(Mandatory,ParameterSetName='Delta')][switch]$Remaining)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'pe-ui-imports.ps1')
if ($Remaining) {
    $root = Join-Path $Folder 'shared-hosts'
    $inputReport = Get-Content -LiteralPath (Join-Path $root 'desktop-roles.json') -Raw | ConvertFrom-Json -DateKind String
    $prior = Get-Content -LiteralPath (Join-Path $root 'entry-roles.json') -Raw | ConvertFrom-Json -DateKind String
    if ($prior.capturedAt -ne $inputReport.capturedAt) {throw 'Mixed inventories'}
    # Only reconsider previously confirmed CLI images, not native hosts
    # with a possibly different managed sidecar at each installation.
    $managed = @{}
    foreach ($item in $prior.evidence) {
        if ($item.managed -and $item.managed.module -eq $item.path) { $managed[$item.managed.moduleHash]=$true }
    }
} else {
    $inputReport = Get-Content -LiteralPath (Join-Path $Folder 'full-depth-families.json') -Raw |
        ConvertFrom-Json -DateKind String
    if (Test-Path -LiteralPath $OutputDirectory) { throw 'Output directory already exists' }
    $root = (New-Item -ItemType Directory -Path $OutputDirectory).FullName
}

function Test-LocalImageFile([string]$Path) {
    if ($Path -notmatch '^[A-Za-z]:\\' -or [IO.DriveInfo]::new($Path.Substring(0,1)).DriveType -ne 'Fixed' -or
        ![IO.File]::Exists($Path)) { return $false }
    for ($part=$Path; $part; $part=[IO.Path]::GetDirectoryName($part)) {
        if ([int][IO.File]::GetAttributes($part) -band 0x441400) { return $false }
    }
    return $true
}

# Only accept a CLI entry method together with corroborating member references.
# These labels describe the host. A server or launcher may still open its own windows.
$rules = @(
    @('ServiceHub host','^ServiceHub\.Host(\.dotnet)?\.Program$', 'Microsoft.ServiceHub.HostLib.Program::MainAsync'),
    @('ServiceHub controller','^Microsoft\.ServiceHub\.Controller\.Program$', 'Microsoft.ServiceHub.Controller.Controller::MainAsync'),
    @('Test execution host','\.TestTools\.Agent\.AgentProcess$', 'Microsoft.VisualStudio.TestTools.Agent.ITestAgentProcessProxy::RegisterTestAgent'),
    @('Test collection host','\.TestTools\.Agent\.AgentProcess$', 'Microsoft.VisualStudio.TestTools.Agent.IDataCollectionAgentProcessProxy::RegisterDataCollectionAgent'),
    @('Windows Forms design host','^([^.]+\.)?Program$', 'Microsoft.DotNet.DesignTools.Server.Program::Main', 'Microsoft.WinForms.DesignTools.Utilities.FixUpNetCoreTypes::Initialize'),
    @('Managed application host','\.HostingProcess\.EntryPoint$', 'Microsoft.VisualStudio.HostingProcess.Synchronize::get_StartRunningUsersAssembly'),
    @('Worker role host','\.Hosts\.Worker\.Loader$', 'Microsoft.WindowsAzure.ServiceRuntime.Implementation.Loader.RoleRuntimeBridge::InitializeRole', 'Microsoft.WindowsAzure.ServiceRuntime.Implementation.Loader.RoleRuntimeBridge::StartRole'),
    @('Evaluation host','\.Container\.EvaluationContainerMain$', 'Microsoft.Mashup.Evaluator.EvaluationHost::Run'),
    @('Windows service entry','\.Program$', 'System.ServiceProcess.ServiceBase::Run', 'System.ServiceProcess.ServiceBase::set_ServiceName'),
    @('Windows XAML application','\.Program$', 'Windows.UI.Xaml.Application::Start', 'Windows.UI.Xaml.Window::Activate')
)
if ($Remaining) {
    # Match library contracts independently of the entry class and path.
    $rules = @(
        @('Windows toast actions','.', 'Microsoft.Toolkit.Uwp.Notifications.ToastNotificationManagerCompat::WasCurrentProcessToastActivated',
          'Microsoft.Toolkit.Uwp.Notifications.ToastContentBuilder::AddButton','Microsoft.Toolkit.Uwp.Notifications.ToastContentBuilder::Show'),
        @('OLE DB data adapter','.', 'System.Data.OleDb.OleDbConnection::.ctor', 'System.Data.Common.DbConnection::Open',
          'System.Data.OleDb.OleDbDataAdapter::.ctor','System.Data.Common.DataAdapter::Fill'),
        @('ASP.NET hosting environment','.', 'System.Web.Hosting.HostingEnvironment::RegisterObject',
          'System.Web.Hosting.HostingEnvironment::UnregisterObject','System.Web.Hosting.IRegisteredObject::Stop'),
        @('Response time listener','.', 'Microsoft.Performance.ResponseTime.RealtimeResponsivenessListener::.ctor',
          'Microsoft.Performance.ResponseTime.RealtimeResponsivenessListener::add_TargetCreated','System.Diagnostics.Process::GetProcessById'),
        @('WinRT package deployment','.', 'Windows.Management.Deployment.PackageManager::AddPackageAsync',
          'Windows.Management.Deployment.PackageManager::RegisterPackageAsync','Windows.Management.Deployment.PackageManager::RemovePackageAsync'),
        @('Child process with redirected streams','.', 'System.Diagnostics.Process::Start','System.Diagnostics.Process::WaitForExit',
          'System.Diagnostics.Process::BeginOutputReadLine','System.Diagnostics.Process::BeginErrorReadLine'),
        @('Shell URI delegation','.', 'System.Uri::get_AbsoluteUri','System.Runtime.InteropServices.Marshal::StringToHGlobalUni',
          'shell32.dll::ShellExecuteEx'),
        @('WMI and child process','.', 'System.Management.ManagementObjectSearcher::Get','System.Diagnostics.Process::Start',
          'System.Diagnostics.ProcessStartInfo::set_WindowStyle','System.Diagnostics.Process::WaitForExit'),
        @('ETW session listener','.', 'Microsoft.Diagnostics.Tracing.Session.TraceEventSession::EnableProvider',
          'Microsoft.Diagnostics.Tracing.TraceEventDispatcher::Process','Microsoft.Diagnostics.Tracing.Session.TraceEventSession::Dispose'),
        @('Isolated managed execution domain','.', 'System.AppDomain::CreateDomain','System.AppDomain::CreateInstanceAndUnwrap',
          'System.Runtime.Remoting.Lifetime.LifetimeServices::set_LeaseTime'),
        @('ClickOnce deployment launcher','.', 'System.Diagnostics.Process::Start', 'System.Diagnostics.ProcessStartInfo::get_Arguments',
          'System.Diagnostics.ProcessStartInfo::set_UseShellExecute','System.Deployment.Application.ApplicationDeployment::get_CurrentDeployment',
          'System.Deployment.Application.ApplicationDeployment::get_ActivationUri','clr::GetAssemblyIdentityFromFile'),
        @('Installer engine launcher','.', 'Microsoft.VisualStudio.Setup.Cache.IInstance::get_EnginePath',
          'Microsoft.VisualStudio.Setup.Services.IProcessService::CreateProcess',
          'Microsoft.VisualStudio.Setup.Services.IProcess::Start','Microsoft.VisualStudio.Setup.Services.IProcess::WaitForExit'),
        @('Installer tool runner','.', 'Microsoft.VisualStudio.Setup.Cache.IQuery::GetAllInstances',
          'Microsoft.VisualStudio.Setup.Installer.Tool::Run','Microsoft.VisualStudio.Setup.Result::get_ExitCode')
    )
}
$members = @{}
foreach ($rule in $rules) { foreach ($symbol in $rule[2..($rule.Count-1)]) { $members[$symbol] = 1 } }
$modules = @{}
$errors = [Collections.Generic.List[object]]::new()
$entries = [Collections.Generic.List[object]]::new()
$catalog = @{}
function Get-ManagedEntryRole([string]$Path) {
    if ($catalog.ContainsKey($Path)) {return $catalog[$Path]}
    $stream = $reader = $null
    try {
        $stream = [IO.File]::Open($Path, 'Open', 'Read', [IO.FileShare]'ReadWrite,Delete')
        $reader = [Reflection.PortableExecutable.PEReader]::new($stream)
        if (!$reader.HasMetadata) {return}
        $clr = $reader.PEHeaders.CorHeader
        $token = $clr.EntryPointTokenOrRelativeVirtualAddress
        if (($token -shr 24) -ne 6 -or ($clr.Flags -band [Reflection.PortableExecutable.CorFlags]::NativeEntryPoint)) {return}
        $meta = [Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($reader)
        $entry = $meta.GetMethodDefinition([Reflection.Metadata.Ecma335.MetadataTokens]::MethodDefinitionHandle($token -band 0xFFFFFF))
        $type = $meta.GetTypeDefinition($entry.GetDeclaringType())
        $className = $meta.GetString($type.Namespace) + '.' + $meta.GetString($type.Name)
        $method = $meta.GetString($entry.Name)
        $evidence = @{}
        $title = @()
        foreach ($handle in $meta.MemberReferences) {
            $member = $meta.GetMemberReference($handle)
            if ($member.Parent.Kind -ne 'TypeReference') {continue}
            $owner = $meta.GetTypeReference([Reflection.Metadata.TypeReferenceHandle]$member.Parent)
            $ref = $meta.GetString($owner.Namespace) + '.' + $meta.GetString($owner.Name) + '::' + $meta.GetString($member.Name)
            if ($members.ContainsKey($ref)) { $evidence[$ref] = $true }
            if ($ref -match '::(SetTitleBar|set_ExtendViewIntoTitleBar|set_ExtendsContentIntoTitleBar|set_FormBorderStyle|set_ControlBox|set_WindowStyle)$') {
                $title += $ref
            }
        }
        if ($Remaining) {
            foreach ($handle in $meta.MethodDefinitions) {
                $methodDef=$meta.GetMethodDefinition($handle)
                if (!($methodDef.Attributes -band [Reflection.MethodAttributes]::PinvokeImpl)) {continue}
                $import=$methodDef.GetImport()
                $lib=$meta.GetString($meta.GetModuleReference($import.Module).Name).ToLowerInvariant()
                $symbol=$lib + '::' + $meta.GetString($import.Name)
                if ($members.ContainsKey($symbol)) { $evidence[$symbol]=$true }
            }
        }
        $roles = @(foreach ($rule in $rules) {
            if ($method -notin 'Main','<Main>' -or $className -cnotmatch $rule[1]) { continue }
            $required = $rule[2..($rule.Count-1)]
            if (!@($required | Where-Object { !$evidence.ContainsKey($_) }).Count) { $rule[0] }
        })
        $refs = @(foreach ($handle in $meta.AssemblyReferences) {
            $a = $meta.GetAssemblyReference($handle)
            $name = $meta.GetString($a.Name)
            if ($name -match '^Microsoft\.(DotNet|WinForms)\.DesignTools\.Server$') {
                [ordered]@{ name=$name; version=[string]$a.Version }
            }
        })
        $catalog[$Path] = [ordered]@{
            module=$Path; moduleHash=(Get-FileHash -LiteralPath $Path).Hash.ToLowerInvariant()
            entry=$className+'::'+$method; matches=@($evidence.Keys | Sort-Object)
            titleSetters=@($title | Sort-Object -Unique); sharedRefs=$refs
            role=if ($roles.Count -eq 1) {$roles[0]} else {$null}
        }
        return $catalog[$Path]
    } finally {
        if ($reader) {$reader.Dispose()}
        if ($stream) {$stream.Dispose()}
    }
}

function Get-PackageRole([string]$Path) {
    $manifest = Join-Path ([IO.Path]::GetDirectoryName($Path)) 'AppxManifest.xml'
    if (!(Test-LocalImageFile $manifest) -or [IO.FileInfo]::new($manifest).Length -gt 2MB) { return }
    $doc = [xml]::new()
    $doc.XmlResolver = $null
    $settings = [Xml.XmlReaderSettings]::new()
    $settings.DtdProcessing = [Xml.DtdProcessing]::Prohibit
    $r = [Xml.XmlReader]::Create($manifest,$settings)
    try { $doc.Load($r) } finally { $r.Dispose() }
    $apps = @($doc.Package.Applications.Application | Where-Object {
        $_.Executable -eq [IO.Path]::GetFileName($Path) -and $_.EntryPoint -and $_.EntryPoint -ne 'Windows.FullTrustApplication'
    })
    if ($apps.Count -ne 1 -or $apps[0].VisualElements.AppListEntry -ne 'none') { return }
    [ordered]@{ manifest=$manifest; applicationId=$apps[0].Id; entry=$apps[0].EntryPoint
        architecture=$doc.Package.Identity.ProcessorArchitecture; appListEntry='none' }
}

function Add-DesignModule([string]$Path, $Reference) {
    $dir = [IO.Directory]::GetParent([IO.Path]::GetDirectoryName($Path))
    if (!$dir) {return}
    $name = $Reference.name
    $file = Join-Path $dir.FullName "Common/$name.dll"
    if (!(Test-LocalImageFile $file)) {return}
    if (!$modules.ContainsKey($file)) {
        $meta = Read-ImageMetadata $file
        if (!$meta.managed -or $meta.frameworks -notcontains 'Windows Forms') {return}
        $stream = [IO.File]::OpenRead($file)
        $reader = $null
        try {
            $reader = [Reflection.PortableExecutable.PEReader]::new($stream)
            $md = [Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($reader)
            $assembly = $md.GetAssemblyDefinition()
            if ($md.GetString($assembly.Name) -cne $name) {return}
            $modules[$file] = [ordered]@{path=$file; sha256=(Get-FileHash -LiteralPath $file).Hash.ToLowerInvariant()
                version=[string]$assembly.Version; references=$meta.frameworks; sidecarReferences=@(); entries=@()}
        } finally {
            if ($reader) {$reader.Dispose()}
            $stream.Dispose()
        }
    }
    if ($modules[$file].version -eq $Reference.version) { $modules[$file].entries += $Path }
}

$pending = @()
$assigned = @()
foreach ($g in $inputReport.unresolvedGroups) {
    if ($Remaining -and !$managed.ContainsKey($g.sha256)) { $pending += $g; continue }
    $all = @(foreach ($path in $g.paths) {
        try {
            if (!(Test-LocalImageFile $path)) {throw 'Image unavailable or nonlocal'}
            $proof = Get-ManagedEntryRole $path
            if ($Remaining -and !$proof) {throw 'Missing managed entry'}
            if (!$proof) {
                $sidecar = [IO.Path]::ChangeExtension($path,'dll')
                if ((Test-LocalImageFile $sidecar) -and [IO.FileInfo]::new($path).Length -lt 4MB) {
                    $stub = [Text.Encoding]::Latin1.GetString([IO.File]::ReadAllBytes($path))
                    if ($stub.Contains('hostfxr') -and $stub.Contains([IO.Path]::GetFileName($sidecar)+[char]0)) {
                        $proof = Get-ManagedEntryRole $sidecar
                    }
                }
            }
            $package = if (!$Remaining) { Get-PackageRole $path }
            if (!$proof -and !$package) { continue }
            $hash = if ($proof.module -eq $path) { $proof.moduleHash } else { (Get-FileHash -LiteralPath $path).Hash }
            if ($hash -ne $g.sha256) { throw 'Image changed' }
            $kind = $proof.role
            if (!$kind -and $package) { $kind = 'Unlisted packaged entry' }
            if ($kind -eq 'Windows Forms design host') {
                foreach ($reference in $proof.sharedRefs) { Add-DesignModule $path $reference }
            }
            $record = [ordered]@{ path=$path; kind=$kind; managed=$proof; package=$package }
            $entries.Add($record)
            if ($kind) { $record }
        } catch {
            $errors.Add([ordered]@{path=$path; error=$_.Exception.Message})
        }
    })
    $kinds = @($all | ForEach-Object { $_.kind } | Sort-Object -Unique)
    if ($all.Count -eq $g.paths.Count -and $kinds.Count -eq 1) {
        $assigned += [ordered]@{sha256=$g.sha256; machine=$g.machine; paths=$g.paths; kind=$kinds[0]; verified=$false}
    } else { $pending += $g }
}
$byRole = [ordered]@{}
$assigned | Group-Object { $_.kind } | Sort-Object Name | ForEach-Object { $byRole[$_.Name]=$_.Count }
$common = @($modules.Values | Where-Object { $_.entries.Count } | Sort-Object { $_.path })
$summary = [ordered]@{inputGroups=$inputReport.unresolvedGroups.Count; assignedGroups=$assigned.Count
    assignedPaths=@($assigned | ForEach-Object { $_.paths }).Count; byRole=$byRole; matchingModules=$common.Count
    pendingGroups=$pending.Count; pendingPaths=@($pending | ForEach-Object { $_.paths }).Count; errors=$errors.Count}
if ($summary.assignedGroups + $summary.pendingGroups -ne $inputReport.summary.pendingGroups -or
    $summary.assignedPaths + $summary.pendingPaths -ne $inputReport.summary.pendingPaths) {throw 'Incomplete partition'}
if ($Remaining) {
    $before=@($inputReport.unresolvedGroups | ForEach-Object { $hash=$_.sha256; $_.paths | ForEach-Object { "$hash|$_" } })
    $after=@(($assigned+$pending) | ForEach-Object { $hash=$_.sha256; $_.paths | ForEach-Object { "$hash|$_" } })
    if (@($after | Sort-Object -Unique).Count -ne $before.Count -or (Compare-Object $before $after)) {throw 'Invalid delta partition'}
    [ordered]@{capturedAt=$inputReport.capturedAt; observedAt=(Get-Date -Format o); inputReport='desktop-roles.json'
        summary=$summary; assigned=$assigned; evidence=$entries; errors=$errors; unresolvedGroups=$pending
        note='Static CLI entry methods and reference sets only. No absence of windows or title verification inferred.'} |
        ConvertTo-Json -Depth 11 | Set-Content -LiteralPath (Join-Path $root 'managed-entry-delta.json') -Encoding utf8NoBOM
    $summary | ConvertTo-Json -Depth 5
    return
}
[ordered]@{capturedAt=$inputReport.capturedAt; summary=$summary; assigned=$assigned; evidence=$entries
    errors=$errors; unresolvedGroups=$pending
    note='Static entry roles only. No launch, visibility, title verification or absence of UI inferred.'} |
    ConvertTo-Json -Depth 11 | Set-Content -LiteralPath (Join-Path $root 'entry-roles.json') -Encoding utf8NoBOM
[ordered]@{inventoryTime=$inputReport.capturedAt; records=$common
    note='Shared assemblies with matching identity, version and Windows Forms references. Actual loaded paths unverified.'} |
    ConvertTo-Json -Depth 7 | Set-Content -LiteralPath (Join-Path $root 'shared-modules.json') -Encoding utf8NoBOM
$summary | ConvertTo-Json -Depth 5
$errors | Select-Object -First 3 | Format-List

