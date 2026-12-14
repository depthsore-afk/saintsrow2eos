param([Parameter(Mandatory)][string]$Executable)
$ErrorActionPreference = 'Stop'
$runtime = "${env:ProgramFiles(x86)}\Microsoft\EdgeWebView\Application"
if (!(Get-ChildItem $runtime -Filter msedgewebview2.exe -Recurse -ErrorAction SilentlyContinue)) {
    $installer = Join-Path $env:RUNNER_TEMP 'MicrosoftEdgeWebview2Setup.exe'
    Invoke-WebRequest 'https://go.microsoft.com/fwlink/p/?LinkId=2124703' -OutFile $installer
    $setup = Start-Process $installer -ArgumentList '/silent', '/install' -Wait -PassThru
    if ($setup.ExitCode -ne 0) { throw "WebView2 install failed ($($setup.ExitCode))" }
}
$process = Start-Process -FilePath (Resolve-Path $Executable) -PassThru
try {
    $deadline = [DateTime]::UtcNow.AddSeconds(35)
    do {
        $process.Refresh()
        if ($process.HasExited) { throw "Early exit ($($process.ExitCode))" }
        if ($process.MainWindowTitle -eq 'Компаньон · Настройка') { break }
        Start-Sleep -Milliseconds 250
    } while ([DateTime]::UtcNow -lt $deadline)
    if ($process.MainWindowTitle -ne 'Компаньон · Настройка') { throw 'Setup screen did not signal readiness' }
    $null = $process.Handle
    if (!$process.CloseMainWindow() -or !$process.WaitForExit(10000) -or $process.ExitCode -ne 0) {
        throw 'Tauri did not close cleanly'
    }
} finally {
    if (!$process.HasExited) { $process.Kill(); $process.WaitForExit() }
}
