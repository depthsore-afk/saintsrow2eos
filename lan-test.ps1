param([Parameter(Mandatory)][ValidateSet("host", "join")][string]$Role)
$ErrorActionPreference = 'Stop'
$port = 37409
$udp = [Net.Sockets.UdpClient]::new([Net.Sockets.AddressFamily]::InterNetwork)
try {
    $udp.Client.ReceiveTimeout = 15000
    $udp.EnableBroadcast = $true
    $sender = [Net.IPEndPoint]::new([Net.IPAddress]::Any, 0)
    if ($Role -eq 'host') {
        $udp.Client.Bind([Net.IPEndPoint]::new([Net.IPAddress]::Any, $port))
        Write-Host 'Listening for the friend for 15 seconds. Run the join test now.'
        $data = $udp.Receive([ref]$sender)
        $message = [Text.Encoding]::ASCII.GetString($data)
        if ($sender.Address.ToString() -ne '10.203.72.2' -or $message -notmatch '^SR2-EOS-[a-f0-9]{32}$') {
            throw 'Unexpected probe source or contents.'
        }
        [void]$udp.Send($data, $data.Length, $sender)
        Write-Host 'Received the broadcast and sent the unicast reply.'
    } else {
        $udp.Client.Bind([Net.IPEndPoint]::new([Net.IPAddress]::Parse('10.203.72.2'), 0))
        $probe = 'SR2-EOS-' + [guid]::NewGuid().ToString('N')
        $data = [Text.Encoding]::ASCII.GetBytes($probe)
        [void]$udp.Send($data, $data.Length, '10.203.72.3', $port)
        $reply = $udp.Receive([ref]$sender)
        if ($sender.Address.ToString() -ne '10.203.72.1' -or [Text.Encoding]::ASCII.GetString($reply) -ne $probe) {
            throw 'Unexpected reply.'
        }
        Write-Host 'PASS: broadcast crossed EOS and the matching unicast reply came back.'
    }
} finally {
    $udp.Dispose()
}
