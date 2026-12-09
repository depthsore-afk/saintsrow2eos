param([Parameter(Mandatory)][string]$Executable)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
$process = Start-Process -FilePath (Resolve-Path $Executable) -PassThru
try {
    $deadline = [DateTime]::UtcNow.AddSeconds(35)
    $found = $false
    do {
        $process.Refresh()
        if ($process.HasExited) { throw "Tauri exited early with code $($process.ExitCode)" }
        if ($process.MainWindowHandle -ne 0) {
            $root = [Windows.Automation.AutomationElement]::FromHandle($process.MainWindowHandle)
            $condition = [Windows.Automation.PropertyCondition]::new(
                [Windows.Automation.AutomationElement]::NameProperty, 'Выбрать файл')
            $button = $root.FindFirst([Windows.Automation.TreeScope]::Descendants, $condition)
            $found = $button -and !$button.Current.IsOffscreen
        }
        if (!$found) { Start-Sleep -Milliseconds 400 }
    } while (!$found -and [DateTime]::UtcNow -lt $deadline)
    if (!$found) { throw 'Russian setup screen did not appear' }
    $null = $process.Handle
    if (!$process.CloseMainWindow() -or !$process.WaitForExit(10000) -or $process.ExitCode -ne 0) {
        throw 'Tauri did not close cleanly'
    }
} finally {
    if (!$process.HasExited) { $process.Kill(); $process.WaitForExit() }
}
