$ErrorActionPreference = 'Stop'

$address = $env:BW_ADDRESS
$portText = $env:BW_PORT
$slotText = $env:BW_SLOT
$token = $env:BW_TOKEN

if ([string]::IsNullOrWhiteSpace($address)) {
    [Console]::Error.WriteLine('A server address is required.')
    exit 2
}

$parsedAddress = $null
if (-not [System.Net.IPAddress]::TryParse($address, [ref]$parsedAddress)) {
    $hostPattern = '^(?=.{1,253}$)(?!-)[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?(?:\.(?!-)[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?)*$'
    if ($address -notmatch $hostPattern) {
        [Console]::Error.WriteLine('Enter a valid IPv4 address or DNS hostname.')
        exit 2
    }
}
elseif ($parsedAddress.AddressFamily -ne [System.Net.Sockets.AddressFamily]::InterNetwork) {
    [Console]::Error.WriteLine('Enter an IPv4 address or DNS hostname, not an IPv6 address.')
    exit 2
}

$port = 0
if (-not [int]::TryParse($portText, [ref]$port) -or $port -lt 1 -or $port -gt 65535) {
    [Console]::Error.WriteLine('Enter a TCP port from 1 to 65535.')
    exit 2
}

$slot = 0
if (-not [int]::TryParse($slotText, [ref]$slot) -or $slot -lt 1 -or $slot -gt 4) {
    [Console]::Error.WriteLine('The player slot must be from 1 to 4.')
    exit 2
}

if ($token -notmatch '^[0-9a-fA-F]{32}$') {
    [Console]::Error.WriteLine('The session token must be the 32-character token printed by the running server.')
    exit 2
}

exit 0
