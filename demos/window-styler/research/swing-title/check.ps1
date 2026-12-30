param(
    [Parameter(Mandatory)][string]$Java,
    [Parameter(Mandatory)][string]$Runner,
    [string]$Adapter,
    [switch]$WindowPress,
    [switch]$BundledWindowPress,
    [ValidateSet('legacy','legacy-modal','sample','pending','installed','jdk-modal','nimbus','metal','jdk-metal','roles','handoff','paint','skins','reuse','reuse-metal','reuse-nimbus','metal-root','metal-state','metal-modal','metal-access','editpad','jconsole-dialog')][string]$Case='sample'
)
$ErrorActionPreference='Stop'
$kit=(Resolve-Path "$PSScriptRoot/../../out/swing-kit").Path
if (!$Adapter) {$Adapter=Join-Path $kit 'SwingTitle.jar'}
$Adapter=(Resolve-Path $Adapter).Path
$dir=(New-Item -ItemType Directory -Path (Join-Path $kit "$Case-$(Get-Date -Format yyyyMMdd-HHmmss)")).FullName
$arguments=if ($Case -in 'legacy','legacy-modal') {
    $lib=Join-Path (Split-Path (Split-Path $Java)) 'lib'
    $console=(Resolve-Path "$lib/jconsole.jar").Path
    $tools=(Resolve-Path "$lib/tools.jar").Path
    @("-javaagent:$Adapter", "-javaagent:$kit/LegacySwingCheck.jar=$dir", '-Duser.language=en',
      '-cp',"$console;$tools",'sun.tools.jconsole.JConsole')
} elseif ($Case -eq 'jconsole-dialog') {
    @("-javaagent:$Adapter",'-Dswing.defaultlaf=javax.swing.plaf.metal.MetalLookAndFeel',
       '--add-modules','jdk.jconsole','--add-exports','jdk.jconsole/sun.tools.jconsole=ALL-UNNAMED',
       '--add-exports','jdk.jconsole/sun.tools.jconsole.inspector=ALL-UNNAMED',
       '-cp',"$Adapter;$kit\SwingCheck.jar",'JConsoleDialogCheck',$dir)
} elseif ($Case -eq 'editpad') {
    $editor=@('-Dswing.defaultlaf=javax.swing.plaf.metal.MetalLookAndFeel',
        '--add-modules','jdk.editpad','--add-exports','jdk.editpad/jdk.editpad=ALL-UNNAMED',
        '-cp',"$Adapter;$kit\SwingCheck.jar",'EditPadCheck')
    $baseline=(New-Item -ItemType Directory -Path (Join-Path $dir 'baseline')).FullName
    & $Runner --inactive --timeout-ms 15000 --startup-desktop $Java '-Dwc.baseline=true' @editor $baseline | Out-Host
    Get-ChildItem $baseline -Filter *.log | ForEach-Object { Get-Content $_.FullName | Out-Host }
    if ($LASTEXITCODE -or !(Test-Path "$baseline/selection.txt")) {throw "EditPad baseline failed in $dir"}
    @("-javaagent:$Adapter") + $editor + @($dir)
} elseif ($Case -in 'metal-root','metal-state','metal-modal','metal-access') {
    @("-javaagent:$Adapter",'-cp',"$Adapter;$kit\SwingCheck.jar",'MetalRootCheck',$dir,$Case)
} elseif ($Case -in 'installed','jdk-modal','nimbus','jdk-metal','paint','skins','reuse','reuse-metal','reuse-nimbus') {
    @("-javaagent:$Adapter", "-javaagent:$kit\SwingCheck.jar=$dir", '-Duser.language=en',
       '-m','jdk.jconsole/sun.tools.jconsole.JConsole')
} else {
    @('-cp',"$Adapter;$kit\SwingCheck.jar",'SwingCheck',$dir,$Case)
}
if ($Case -eq 'legacy-modal') { $arguments=@('-Dwc.inspectModal=true')+$arguments }
if ($Case -eq 'jdk-modal') {
    $arguments=@('-Dwc.inspectModal=true','--add-exports','jdk.jconsole/sun.tools.jconsole.inspector=ALL-UNNAMED')+$arguments
}
if ($Case -eq 'skins') { $arguments=@('-Dwc.observePaint=true','-Dwc.switchSkins=true')+$arguments }
if ($Case -eq 'paint') { $arguments=@('-Dwc.observePaint=true')+$arguments }
if ($Case -in 'reuse','reuse-metal','reuse-nimbus') { $arguments=@('-Dwc.observePaint=true','-Dwc.reuseDelegate=true')+$arguments }
if ($Case -in 'jdk-metal','reuse-metal') {
    $arguments=@('-Dswing.defaultlaf=javax.swing.plaf.metal.MetalLookAndFeel')+$arguments
}
if ($Case -in 'nimbus','reuse-nimbus') {
    $arguments=@('-Dswing.defaultlaf=javax.swing.plaf.nimbus.NimbusLookAndFeel')+$arguments
}
if ($WindowPress -or $BundledWindowPress) {
    if ($WindowPress -and $BundledWindowPress) { throw 'Choose explicit or bundled notifications' }
    if ($Case -notin 'legacy-modal','skins','metal-modal') { throw 'Choose a Swing window interruption scenario' }
    $arguments = @('-Dwc.windowPress=true') + @($arguments | ForEach-Object {
        if ($WindowPress -and $_ -ceq "-javaagent:$Adapter") { "-javaagent:$Adapter=window-press" } else { $_ }
    })
}
& $Runner --inactive --timeout-ms 15000 --startup-desktop $Java @arguments
$exitCode=$LASTEXITCODE
Get-FileHash $Adapter | Select-Object Hash,Path | ConvertTo-Json | Set-Content "$dir/adapter.json"
if ($WindowPress -or $BundledWindowPress) {
    Get-FileHash (Join-Path (Split-Path $Adapter) 'SwingWindowPress64.dll') |
        Select-Object Hash,Path | ConvertTo-Json | Set-Content "$dir/peer.json"
}
$dir
Get-ChildItem $dir -Filter *.log | ForEach-Object { Get-Content $_.FullName }
if ($WindowPress -or $BundledWindowPress) {
    $lines = Get-Content -LiteralPath "$dir/result.log"
    $expected = if ($Case -eq 'skins') {3} else {1}
    if (@($lines -cmatch '^native owner disable round trip (stale=0 observers=0|root=0 document=0)$').Count -ne $expected -or
        ($Case -eq 'metal-modal' -and ($lines -cnotcontains 'native dialog stale=0 fresh=1 observers=0' -or
            $lines -cnotcontains 'native overlap observers=2,1,0' -or $lines -cnotcontains 'native detach observers=0'))) { throw "Missing native window press evidence in $dir" }
}
if ($Case -in 'reuse','reuse-metal','reuse-nimbus') {
    $lines=Get-Content "$dir/result.log"
    if (!($lines -match '^same delegate UI events=0 .* oldStrip=false stale=false listeners=0$') -or
        !($lines -match '^first replacement paint left=0 oldStrip=false$')) {
        throw "Same delegate handoff failed in $dir"
    }
}
if ($Case -eq 'skins' -and @(Select-String -LiteralPath "$dir/result.log" -Pattern '^skin interrupted=\d oldPressed=false newPressed=false listeners=0$').Count -ne 3) {
    throw "Missing skin change input evidence ($exitCode)"
}
if ($Case -in 'legacy-modal','jdk-modal' -and !(Select-String -LiteralPath "$dir/result.log" -Quiet -Pattern '^inspector access APPLICATION_MODAL ownerEnabled=(true|false) close=0 OK=2 listeners=0$')) {
    throw "Missing cached action evidence during inspector prompt ($exitCode)"
}
if ($Case -eq 'legacy-modal' -and !(Select-String -LiteralPath "$dir/result.log" -Pattern '^PASS installed Swing Java 8 mouse' -Quiet)) {
    throw "Missing legacy mouse event evidence ($exitCode)"
}
if ($exitCode -or !(Select-String -LiteralPath "$dir/result.log" -Pattern '^PASS (handoff,|installed Swing|capabilities,|Metal )' -Quiet)) {
    throw "Swing verification failed ($exitCode)"
}
