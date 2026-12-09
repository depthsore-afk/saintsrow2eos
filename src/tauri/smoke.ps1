param([Parameter(Mandatory)][string]$Executable)
$ErrorActionPreference = 'Stop'
$runtime = "${env:ProgramFiles(x86)}\Microsoft\EdgeWebView\Application"
if (!(Get-ChildItem $runtime -Filter msedgewebview2.exe -Recurse -ErrorAction SilentlyContinue)) {
    $installer = Join-Path $env:RUNNER_TEMP 'MicrosoftEdgeWebview2Setup.exe'
    Invoke-WebRequest 'https://go.microsoft.com/fwlink/p/?LinkId=2124703' -OutFile $installer
    $setup = Start-Process $installer -ArgumentList '/silent', '/install' -Wait -PassThru
    if ($setup.ExitCode -ne 0) { throw "WebView2 install failed ($($setup.ExitCode))" }
}
$env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS = '--remote-debugging-port=9222'
$process = Start-Process -FilePath (Resolve-Path $Executable) -PassThru
try {
    node "$PSScriptRoot/smoke.mjs"
    if ($LASTEXITCODE) {
        $process.Refresh()
        Write-Host "Exited=$($process.HasExited) Window=$($process.MainWindowTitle)"
        Get-Process msedgewebview2 -ErrorAction SilentlyContinue | Select-Object Id,Path | Format-Table
        throw 'WebView setup check failed'
    }
    $process.Refresh()
    $null = $process.Handle
    if (!$process.CloseMainWindow() -or !$process.WaitForExit(10000) -or $process.ExitCode -ne 0) {
        throw 'Tauri did not close cleanly'
    }
} finally {
    if (!$process.HasExited) { $process.Kill(); $process.WaitForExit() }
    Remove-Item Env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS
}
