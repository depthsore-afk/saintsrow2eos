param([Parameter(Mandatory)][string]$Executable)
$ErrorActionPreference = 'Stop'
$env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS = '--remote-debugging-port=9222'
$process = Start-Process -FilePath (Resolve-Path $Executable) -PassThru
try {
    node "$PSScriptRoot/smoke.mjs"
    if ($LASTEXITCODE) { throw 'WebView setup check failed' }
    $process.Refresh()
    $null = $process.Handle
    if (!$process.CloseMainWindow() -or !$process.WaitForExit(10000) -or $process.ExitCode -ne 0) {
        throw 'Tauri did not close cleanly'
    }
} finally {
    if (!$process.HasExited) { $process.Kill(); $process.WaitForExit() }
    Remove-Item Env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS
}
