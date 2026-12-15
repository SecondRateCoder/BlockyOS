function qmon {
    param([Parameter(Mandatory)][string]$Cmd, [int]$Port = 5555)
    $c = [System.Net.Sockets.TcpClient]::new('127.0.0.1', $Port)
    try {
        $s = $c.GetStream(); $w = [System.IO.StreamWriter]::new($s); $w.AutoFlush = $true
        $buf = New-Object byte[] 65536
        Start-Sleep -Milliseconds 300
        while ($s.DataAvailable) { [void]$s.Read($buf, 0, $buf.Length) }   # discard banner
        $w.Write("$Cmd`r`n"); Start-Sleep -Milliseconds 500
        $sb = [System.Text.StringBuilder]::new()
        while ($s.DataAvailable) {
            $n = $s.Read($buf, 0, $buf.Length)
            [void]$sb.Append([Text.Encoding]::ASCII.GetString($buf, 0, $n)); Start-Sleep -Milliseconds 100
        }
        $sb.ToString()
    } finally { $c.Close() }
}