$ErrorActionPreference = 'Stop'
$prefix = 'UltorRelay-' + $env:ULTOR_SIDE
$names = @("$prefix-Game", "$prefix-Diagnostic")
foreach ($name in $names) {
    $old = Get-NetFirewallRule -Name $name -PolicyStore PersistentStore -ErrorAction SilentlyContinue
    if ($old -and $old.Group -eq 'Ultor Relay') { $old | Remove-NetFirewallRule }
}
if ($env:ULTOR_CLEAN -eq 'yes') { exit 0 }
$local = "10.203.72.$env:ULTOR_SIDE"
$peer = '10.203.72.' + (3 - [int]$env:ULTOR_SIDE)
$adapter = @(Get-NetIPAddress -AddressFamily IPv4 -IPAddress $local | Where-Object {
    $_.PrefixLength -eq 30 -and $_.InterfaceAlias -match '^SR2 EOS( [0-9]+)?$'
})
if ($adapter.Count -ne 1) { throw 'Adapter unavailable' }
$params = @{
  Group = 'Ultor Relay'
  Direction = 'Inbound'
  Protocol = 'UDP'
  Action = 'Allow'
  InterfaceAlias = $adapter[0].InterfaceAlias
  RemoteAddress = $peer
  PolicyStore = 'PersistentStore'
  Enabled = 'True'
}
New-NetFirewallRule @params -Name $names[0] -DisplayName 'Ultor Relay - Saints Row 2' -Program $env:ULTOR_GAME | Out-Null
New-NetFirewallRule @params -Name $names[1] -DisplayName 'Ultor Relay - LAN check' -Program $env:ULTOR_WORKER -LocalPort 37409 | Out-Null
foreach ($name in $names) {
    $rule = Get-NetFirewallRule -Name $name -PolicyStore ActiveStore
    if ($rule.Enabled -ne 'True' -or $rule.Action -ne 'Allow') { throw 'Rule unavailable' }
}
