param([Parameter(Mandatory)][string]$Archive)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
$folder = Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString())
$desktop = Join-Path $folder 'runtime\desktop\SR2-Companion.exe'
$process = $null
try {
    Expand-Archive -LiteralPath $Archive -DestinationPath $folder
    $launcher = Start-Process (Join-Path $folder 'SR2-Companion.exe') -PassThru
    if (!$launcher.WaitForExit(30000) -or $launcher.ExitCode -ne 0) { throw 'Launcher failed' }
    $deadline = [DateTime]::UtcNow.AddSeconds(40)
    do {
        $process = Get-Process -Name SR2-Companion -ErrorAction SilentlyContinue |
            Where-Object Path -eq $desktop | Select-Object -First 1
        if ($process -and $process.MainWindowHandle -ne 0) {
            $root = [Windows.Automation.AutomationElement]::FromHandle($process.MainWindowHandle)
            $condition = [Windows.Automation.PropertyCondition]::new(
                [Windows.Automation.AutomationElement]::NameProperty, 'Открыть файл настроек…')
            $button = $root.FindFirst([Windows.Automation.TreeScope]::Descendants, $condition)
            if ($button -and !$button.Current.IsOffscreen) { break }
        }
        Start-Sleep -Milliseconds 250
    } while ([DateTime]::UtcNow -lt $deadline)
    if (!$button -or $button.Current.IsOffscreen) { throw 'Setup screen did not appear' }
    # Retain a process handle so ExitCode remains available after the window closes.
    $null = $process.Handle
    $sent = $process.CloseMainWindow()
    $exited = $process.WaitForExit(10000)
    if (!$sent -or !$exited -or $process.ExitCode -ne 0) {
        throw "Desktop shutdown failed (close sent=$sent, exited=$exited, code=$($process.ExitCode))"
    }
} finally {
    if ($process -and !$process.HasExited) { $process.Kill(); $process.WaitForExit() }
    if (Test-Path $folder) { Remove-Item -Recurse -Force -LiteralPath $folder }
}
