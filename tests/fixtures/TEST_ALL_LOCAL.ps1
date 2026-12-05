param(
    [ValidateRange(1, 4)]
    [int]$PlayerCount = 4,
    [ValidateRange(0, 4)]
    [int]$SimulatorCount = 1,
    [ValidateRange(0, 65535)]
    [int]$Port = 0,
    [ValidateRange(0, 3600)]
    [int]$DurationSeconds = 0,
    [switch]$VerifyMovement,
    [switch]$NativeRemoteDraw,
    [switch]$PlayerOnlyTestWarp,
    [switch]$TestSharedChest,
    [switch]$TestSharedDoor,
    [switch]$TestSharedKeyDoor,
    [switch]$TestBoatBoarding,
    [switch]$TestBoatBoardingPositionFixture,
    [switch]$TestRemoteBoatBoarding,
    [switch]$TestBoatBoardingAfterCameraEvent,
    [switch]$TraceSharedChest,
    [switch]$TraceCoop,
    [switch]$TraceProgressApply,
    [switch]$TraceDoors,
    [switch]$TraceDoorTransition,
    [switch]$TraceCombat,
    [switch]$TraceWizzrobe,
    [switch]$TraceCarry,
    [switch]$VerifyCarry,
    [switch]$CaptureCarryVisual,
    [switch]$ProfileCoopActorLookup,
    [switch]$AutoCarryInteract,
    [switch]$TraceMovebox,
    [switch]$TestConfirmedDeletion,
    [switch]$EnableLiveInput,
    [switch]$DisablePlayerProbe,
    [switch]$ForcePadScript,
    [switch]$ClearDefaultPadHold,
    [ValidateRange(0, 10000)]
    [int]$OpeningPadEndFrame = 1600,
    [string]$PackageDirectory,
    [string]$TestWarp,
    [string]$PlayerWarps,
    [string]$TestPlayerPosition,
    [string]$TestPlayerTarget,
    [ValidateRange(1, 4)]
    [int]$TestPlayerTargetPlayer = 1,
    [ValidateRange(1, 10000)]
    [int]$TestPlayerTargetLength = 300,
    [ValidateRange(0, 4)]
    [int]$TestBraceletGrantPlayer = 0,
    [ValidateRange(1, 4)]
    [int]$TestPlayerPositionPlayer = 1,
    [ValidateRange(0, 10000)]
    [int]$TestPlayerPositionHoldRetraces = 0,
    [ValidateRange(0, 10000)]
    [int]$TestPlayerPositionAfterRetrace = 0,
    [string]$TestPlayerPositions,
    [string]$RemoteBoatBoardingPosition = 'sea:-201313:162:308666:0',
    [string]$AdditionalPadScript,
    [string]$SimulatorGameplayPadScript,
    [string]$PlayerPadScripts,
    [string]$StartingCard,
    [string[]]$PlayerStartingCards,
    [string]$SessionDirectory,
    [string]$GameExecutablePath,
    [string]$DiscPath,
    [string]$ModulePath,
    [string]$ServerExecutablePath
)

function Get-PlayerOneRidingStateLines([string[]]$Lines) {
    @($Lines | Where-Object {
        # Require the native ride-status bit even while Link is in a ship
        # procedure. Procedure IDs alone also occur during transitions and do
        # not prove sustained native riding. The caller feeds this parser only
        # Player 1's authority simulator log.
        ($_ -match '^\[coop-local-boat-state\] retrace=\d+ slot=1\b.*\bproc=0x0000008[7-9A-F]\b.*\bride=0x00010000\b') -or
        ($_ -match '^\[coop-sim-ship-input\] after\b.*\bslot=1\b.*\bproc=0x0000008[7-9A-F]\b.*\bride=0x00010000\b') -or
        ($_ -match '^\[coop-sim-ship-input\] after\b.*\bslot=1\b.*\bproc=0x000000AA\b.*\bride=0x00010000\b.*\bshipMode=2\b')
    })
}

function Get-PlayerOneRemoteBoatVisualEvidence([string[]]$Lines) {
    $remoteCollisionLines = @($Lines | Where-Object {
        $_ -match '^\[coop-boat-collision\] registered .* owner=2 actor=0x[0-9A-Fa-f]+\b'
    })
    $remoteCollisionActors = @($remoteCollisionLines | ForEach-Object {
        if ($_ -match '^\[coop-boat-collision\] registered .* owner=2 actor=(0x[0-9A-Fa-f]+)\b') {
            $Matches[1].ToUpperInvariant()
        }
    } | Select-Object -Unique)
    $remoteBoatDrawLines = @($Lines | Where-Object {
        if ($_ -match '^\[coop-boat-render\] native draw submission actor=(0x[0-9A-Fa-f]+)\b.*\bbody-entry=([1-9]\d*)\b.*\bhead-entry=([1-9]\d*)\b') {
            $remoteCollisionActors -contains $Matches[1].ToUpperInvariant()
        } else { $false }
    })
    $ownerTwoPoseLines = @($Lines | Where-Object {
        $_ -match '^\[coop-boat\] authoritative replica update\b' -and
        $_ -match '\bowner=2\b'
    })
    $ownerTwoPoseTuples = @($ownerTwoPoseLines | ForEach-Object {
        $x = [regex]::Match($_, '\bserver-x=(\S+)').Groups[1].Value
        $z = [regex]::Match($_, '\bserver-z=(\S+)').Groups[1].Value
        if ($x -and $z) { "$x,$z" }
    } | Select-Object -Unique)

    [pscustomobject]@{
        RemoteCollisionLines = $remoteCollisionLines
        RemoteCollisionActors = $remoteCollisionActors
        RemoteBoatDrawLines = $remoteBoatDrawLines
        OwnerTwoPoseLines = $ownerTwoPoseLines
        OwnerTwoPoseTuples = $ownerTwoPoseTuples
        HasRemoteCollisionRegistration = ($remoteCollisionActors.Count -gt 0)
        HasRemoteBoatNativeDraw = ($remoteBoatDrawLines.Count -gt 0)
        HasDistinctOwnerTwoHorizontalPoses = ($ownerTwoPoseTuples.Count -ge 2)
    }
}

$ErrorActionPreference = 'Stop'

# Keep every local process in the session on the same actor mode. These values
# are part of the co-op identity, so changing only the rendered clients makes
# the relay reject them against a simulator launched with the defaults below.
$coopActorMode = if ([string]::IsNullOrWhiteSpace($env:BLUEWAKE_COOP_ACTORS)) { '1' } else { $env:BLUEWAKE_COOP_ACTORS }
$coopRuntimeActorMode = if ([string]::IsNullOrWhiteSpace($env:BLUEWAKE_COOP_RUNTIME_ACTORS)) { '1' } else { $env:BLUEWAKE_COOP_RUNTIME_ACTORS }
$coopActorHeapMode = if ([string]::IsNullOrWhiteSpace($env:BLUEWAKE_COOP_ACTOR_HEAP)) {
    if ($coopActorMode -eq '1') { 'extended' } else { 'game' }
} else { $env:BLUEWAKE_COOP_ACTOR_HEAP }

function Add-ProcessStartArgument(
    [System.Diagnostics.ProcessStartInfo]$StartInfo,
    [string]$Argument) {
    # ArgumentList is available in modern .NET but is null on Windows PowerShell
    # 5.1's .NET Framework. Keep the packaged launcher usable from both hosts.
    $argumentList = $StartInfo.ArgumentList
    if ($null -ne $argumentList) {
        $argumentList.Add($Argument)
        return
    }
    $quoted = '"' + $Argument.Replace('"', '\"') + '"'
    if ([string]::IsNullOrEmpty($StartInfo.Arguments)) {
        $StartInfo.Arguments = $quoted
    } else {
        $StartInfo.Arguments += ' ' + $quoted
    }
}

if ($SimulatorCount -gt $PlayerCount) {
    throw 'SimulatorCount cannot exceed PlayerCount because shard N follows Player N+1.'
}
if ($VerifyMovement -and $PlayerCount -lt 2) {
    throw 'VerifyMovement requires at least two players to check input isolation.'
}
if ($TestSharedChest -and
    ($PlayerCount -ne 2 -or $SimulatorCount -ne 1 -or
     $PlayerWarps -notmatch '^1=\d+:Cave10:20:0(?::-?\d+)?;2=\d+:Cave10:20:0(?::-?\d+)?$')) {
    throw 'TestSharedChest requires two players, one simulator, and both PlayerWarps targeting Cave10 room 20 entrance point 0.'
}
if ($TestSharedDoor -and
    ($PlayerCount -ne 2 -or $SimulatorCount -ne 1 -or
     $PlayerWarps -notmatch '^1=\d+:M_NewD2:10:15(?::-?\d+)?;2=\d+:M_NewD2:10:15(?::-?\d+)?$')) {
    throw 'TestSharedDoor requires two players, one simulator, and both PlayerWarps targeting M_NewD2 room 10 point 15.'
}
if ($TestSharedKeyDoor -and
    ($TestSharedDoor -or $PlayerCount -lt 2 -or $PlayerCount -gt 4 -or $SimulatorCount -gt 1 -or
     (-not [string]::IsNullOrWhiteSpace($PlayerWarps) -and
      $PlayerWarps -notmatch '^1=\d+:M_NewD2:0:5(?::-?\d+)?;2=\d+:M_NewD2:0:5(?::-?\d+)?$'))) {
    throw 'TestSharedKeyDoor requires two to four players, zero or one simulator, and either no PlayerWarps or both PlayerWarps targeting M_NewD2 room 0 point 5 (the controllable DRC entry).'
}
if ($TestBoatBoarding -and
    ($PlayerCount -lt 2 -or $SimulatorCount -ne $PlayerCount)) {
    throw 'TestBoatBoarding requires at least two players and one owner simulator shard per player.'
}
if ($TestBoatBoarding -and
    (-not $StartingCard -or $PlayerOnlyTestWarp -or
     -not [string]::IsNullOrWhiteSpace($TestWarp) -or
     -not [string]::IsNullOrWhiteSpace($PlayerWarps) -or
     (-not $TestBoatBoardingPositionFixture -and -not $TestRemoteBoatBoarding -and
      (-not [string]::IsNullOrWhiteSpace($TestPlayerPosition) -or
       -not [string]::IsNullOrWhiteSpace($TestPlayerPositions))))) {
    throw 'TestBoatBoarding requires a real StartingCard; position fixtures require the explicit TestBoatBoardingPositionFixture switch.'
}
if ($TestBoatBoardingPositionFixture -and -not $TestBoatBoarding) {
    throw 'TestBoatBoardingPositionFixture requires TestBoatBoarding.'
}
if ($TestRemoteBoatBoarding -and
    (-not $TestBoatBoarding -or $PlayerCount -ne 2 -or
     $SimulatorCount -ne 2 -or $TestBoatBoardingPositionFixture)) {
    throw 'TestRemoteBoatBoarding requires two players/two simulator shards and cannot combine with TestBoatBoardingPositionFixture.'
}
if ($TestBoatBoardingAfterCameraEvent -and
    (-not $TestBoatBoarding -or -not $TestBoatBoardingPositionFixture)) {
    throw 'TestBoatBoardingAfterCameraEvent requires TestBoatBoarding and TestBoatBoardingPositionFixture.'
}
if ($TestBoatBoarding -and
    ($VerifyMovement -or
     -not [string]::IsNullOrWhiteSpace($AdditionalPadScript))) {
    throw 'TestBoatBoarding uses slot-specific PlayerPadScripts for ordinary movement; omit VerifyMovement and AdditionalPadScript.'
}
if ($TestConfirmedDeletion) {
    $drcWarps = $PlayerWarps -match
        '^1=\d+:M_NewD2:0:5(?::-?\d+)?;2=\d+:M_NewD2:0:5(?::-?\d+)?$'
    $drcPositions = $TestPlayerPositions -match
        '^1=M_NewD2:-?\d+(?:\.\d+)?:-?\d+(?:\.\d+)?:-?\d+(?:\.\d+)?:-?\d+;2=M_NewD2:-?\d+(?:\.\d+)?:-?\d+(?:\.\d+)?:-?\d+(?:\.\d+)?:-?\d+$'
    if ($PlayerCount -ne 2 -or $SimulatorCount -ne 1 -or
        (-not $drcWarps -and -not $drcPositions)) {
        throw 'TestConfirmedDeletion requires two clients, one simulator, and either both PlayerWarps targeting the controllable M_NewD2 room-0 point 5 or both TestPlayerPositions in M_NewD2 room 0.'
    }
}
if ($TestConfirmedDeletion -and
    ($VerifyMovement -or $DurationSeconds -ne 0 -or $ForcePadScript -or
     -not [string]::IsNullOrWhiteSpace($AdditionalPadScript) -or
     -not [string]::IsNullOrWhiteSpace($PlayerPadScripts))) {
    throw 'TestConfirmedDeletion is manual: omit movement/attack scripts, ForcePadScript, and DurationSeconds so the game remains open for your real attack.'
}

$package = if ([string]::IsNullOrWhiteSpace($PackageDirectory)) {
    $PSScriptRoot
} else {
    [System.IO.Path]::GetFullPath($PackageDirectory)
}
if (-not (Test-Path -LiteralPath $package -PathType Container)) {
    throw "Package directory does not exist: $package"
}
$gamePath = if ([string]::IsNullOrWhiteSpace($GameExecutablePath)) {
    Join-Path $package 'BlueWake.exe'
} else {
    [System.IO.Path]::GetFullPath($GameExecutablePath)
}
$serverPath = if ([string]::IsNullOrWhiteSpace($ServerExecutablePath)) {
    Join-Path $package 'BlueWakeServer.exe'
} else {
    [System.IO.Path]::GetFullPath($ServerExecutablePath)
}
$modulePath = if ([string]::IsNullOrWhiteSpace($ModulePath)) {
    $null
} else {
    [System.IO.Path]::GetFullPath($ModulePath)
}
if ($modulePath -and -not (Test-Path -LiteralPath $modulePath -PathType Leaf)) {
    throw "Translated game module does not exist: $modulePath"
}
$discPath = if ([string]::IsNullOrWhiteSpace($DiscPath)) {
    $null
} else {
    [System.IO.Path]::GetFullPath($DiscPath)
}
if ($discPath -and -not (Test-Path -LiteralPath $discPath -PathType Leaf)) {
    throw "Game disc image does not exist: $discPath"
}
$preparePath = Join-Path $package 'PREPARE_PLAYER_DATA.ps1'

if (-not [string]::IsNullOrWhiteSpace($StartingCard)) {
    $StartingCard = [System.IO.Path]::GetFullPath($StartingCard)
    if (-not (Test-Path -LiteralPath $StartingCard -PathType Leaf)) {
        throw "Starting card file does not exist: $StartingCard"
    }
}
if ($PlayerStartingCards) {
    if ($PlayerStartingCards.Count -ne $PlayerCount) {
        throw 'PlayerStartingCards must provide exactly one card path per player slot.'
    }
    for ($cardIndex = 0; $cardIndex -lt $PlayerStartingCards.Count; $cardIndex++) {
        $PlayerStartingCards[$cardIndex] = [System.IO.Path]::GetFullPath($PlayerStartingCards[$cardIndex])
        if (-not (Test-Path -LiteralPath $PlayerStartingCards[$cardIndex] -PathType Leaf)) {
            throw "Starting card for Player $($cardIndex + 1) does not exist: $($PlayerStartingCards[$cardIndex])"
        }
    }
}
if (-not [string]::IsNullOrWhiteSpace($TestWarp)) {
    $warpEntries = $TestWarp.Split(',')
    if ($warpEntries.Count -gt 32 -or
        @($warpEntries | Where-Object {
            $_ -notmatch '^\d+:[A-Za-z0-9_]{1,15}:-?\d+:-?\d+(?::-?\d+)?$'
        }).Count -ne 0) {
        throw 'TestWarp must be up to 32 comma-separated retrace:stage:room:point[:layer] entries.'
    }
}
$playerWarpsBySlot = @{}
if (-not [string]::IsNullOrWhiteSpace($PlayerWarps)) {
    $warpAssignments = $PlayerWarps.Split(';')
    if ($warpAssignments.Count -gt 4 -or
        @($warpAssignments | Where-Object {
            $_ -notmatch '^[1-4]=\d+:[A-Za-z0-9_]{1,15}:-?\d+:-?\d+(?::-?\d+)?$'
        }).Count -ne 0) {
        throw 'PlayerWarps must be semicolon-separated slot=frame:stage:room:point[:layer] entries.'
    }
    $assignedSlots = @($warpAssignments | ForEach-Object { [int]($_.Split('=')[0]) })
    if (($assignedSlots | Select-Object -Unique).Count -ne $assignedSlots.Count) {
        throw 'PlayerWarps may specify each player slot only once.'
    }
    if (@($assignedSlots | Where-Object { $_ -gt $PlayerCount }).Count -ne 0) {
        throw 'PlayerWarps cannot target a player slot above PlayerCount.'
    }
    foreach ($assignment in $warpAssignments) {
        $parts = $assignment.Split('=', 2)
        $playerWarpsBySlot[[int]$parts[0]] = $parts[1]
    }
}
$testPlayerPositionsBySlot = @{}
if (-not [string]::IsNullOrWhiteSpace($TestPlayerPosition) -and
    -not [string]::IsNullOrWhiteSpace($TestPlayerPositions)) {
    throw 'Use either TestPlayerPosition or TestPlayerPositions, not both.'
}
if (-not [string]::IsNullOrWhiteSpace($TestPlayerPosition)) {
    if ($TestPlayerPositionPlayer -gt $PlayerCount) {
        throw 'TestPlayerPositionPlayer cannot target a slot above PlayerCount.'
    }
    $testPlayerPositionsBySlot[$TestPlayerPositionPlayer] = $TestPlayerPosition
}
if (-not [string]::IsNullOrWhiteSpace($TestPlayerPositions)) {
    $positionAssignments = $TestPlayerPositions.Split(';')
    if ($positionAssignments.Count -gt $PlayerCount -or
        @($positionAssignments | Where-Object {
            $_ -notmatch '^[1-4]=[A-Za-z0-9_]{1,8}:-?\d+(?:\.\d+)?:-?\d+(?:\.\d+)?:-?\d+(?:\.\d+)?:-?\d+$'
        }).Count -ne 0) {
        throw 'TestPlayerPositions must be semicolon-separated slot=stage:x:y:z:yaw assignments.'
    }
    foreach ($assignment in $positionAssignments) {
        $parts = $assignment -split '=', 2
        $slot = [int]$parts[0]
        $position = $parts[1]
        if ($slot -gt $PlayerCount) {
            throw 'TestPlayerPositions cannot target a player slot above PlayerCount.'
        }
        if ($testPlayerPositionsBySlot.ContainsKey($slot)) {
            throw 'TestPlayerPositions may specify each player slot only once.'
        }
        $testPlayerPositionsBySlot[$slot] = $position
    }
}
if ($TestPlayerPositionHoldRetraces -gt 0 -and
    $testPlayerPositionsBySlot.Count -eq 0) {
    throw 'TestPlayerPositionHoldRetraces requires TestPlayerPosition or TestPlayerPositions.'
}
if ($TestPlayerPositionAfterRetrace -gt 0 -and
    $testPlayerPositionsBySlot.Count -eq 0) {
    throw 'TestPlayerPositionAfterRetrace requires TestPlayerPosition or TestPlayerPositions.'
}
if ($AutoCarryInteract -and
    (-not $TraceCarry -or
     (-not $testPlayerPositionsBySlot.ContainsKey(1) -and
      [string]::IsNullOrWhiteSpace($TestWarp) -and
      -not $playerWarpsBySlot.ContainsKey(1) -and
      [string]::IsNullOrWhiteSpace($TestPlayerTarget)))) {
    throw 'AutoCarryInteract requires TraceCarry and a Player 1 position, scene warp, or movement waypoint fixture.'
}
if ($VerifyCarry -and
    ($PlayerCount -ne 2 -or $SimulatorCount -gt 1 -or -not $TraceCarry -or
     [string]::IsNullOrWhiteSpace($PlayerWarps) -or
     (-not $testPlayerPositionsBySlot.ContainsKey(1)) -or
     [string]::IsNullOrWhiteSpace($PlayerPadScripts))) {
    throw 'VerifyCarry requires two rendered clients, at most one headless simulator, TraceCarry, PlayerWarps, a Player 1 position fixture (TestPlayerPosition or TestPlayerPositions), and PlayerPadScripts.'
}
if ($CaptureCarryVisual -and (-not $VerifyCarry -or -not $TraceCarry)) {
    throw 'CaptureCarryVisual requires VerifyCarry and TraceCarry.'
}
if (-not [string]::IsNullOrWhiteSpace($TestPlayerTarget) -and
    $TestPlayerTarget -notmatch '^(-?\d+(?:\.\d+)?):(-?\d+(?:\.\d+)?)$') {
    throw 'TestPlayerTarget must be world-x:world-z.'
}
if (-not [string]::IsNullOrWhiteSpace($TestPlayerTarget) -and
    $TestPlayerTargetPlayer -gt $PlayerCount) {
    throw 'TestPlayerTargetPlayer cannot target a slot above PlayerCount.'
}
if (-not [string]::IsNullOrWhiteSpace($TestPlayerTarget) -and
    -not $testPlayerPositionsBySlot.ContainsKey($TestPlayerTargetPlayer)) {
    throw 'TestPlayerTarget requires a position fixture for TestPlayerTargetPlayer.'
}
if ($TestRemoteBoatBoarding) {
    if (-not [string]::IsNullOrWhiteSpace($TestPlayerPosition)) {
        if ($TestPlayerPositionPlayer -ne 1) {
            throw 'TestRemoteBoatBoarding positions only Player 1 at the shared simulator/client anchor.'
        }
        $testPlayerPositionsBySlot[1] = $TestPlayerPosition
    }
    if ($testPlayerPositionsBySlot.Count -eq 0) {
        $testPlayerPositionsBySlot[1] = $RemoteBoatBoardingPosition
    }
    if ($testPlayerPositionsBySlot.Count -ne 1 -or
        -not $testPlayerPositionsBySlot.ContainsKey(1) -or
        $testPlayerPositionsBySlot[1] -notmatch '^sea:') {
        throw 'TestRemoteBoatBoarding requires one Player 1 sea position; set RemoteBoatBoardingPosition or TestPlayerPositions for slot 1 only.'
    }
}
if ($TestSharedKeyDoor) {
    if (-not [string]::IsNullOrWhiteSpace($TestPlayerPosition) -and
        $TestPlayerPositionPlayer -ne 1) {
        throw 'TestSharedKeyDoor can position only Player 1.'
    }
    if (-not $testPlayerPositionsBySlot.ContainsKey(1)) {
        # The live room-0 type-4 Door10 is at (-800,200,3950). Place Player 1
        # well inside its proximity area, facing it; collision and the A-button
        # unlock still run through the retail actor/gameplay path.
        $testPlayerPositionsBySlot[1] = 'M_NewD2:-800:200:4000:-32768'
    }
}
if ($TestBoatBoardingPositionFixture -and
    ($testPlayerPositionsBySlot.Count -ne 2 -or
     -not $testPlayerPositionsBySlot.ContainsKey(1) -or
     -not $testPlayerPositionsBySlot.ContainsKey(2) -or
     @($testPlayerPositionsBySlot.Values | Where-Object {
         $_ -notmatch '^sea:'
     }).Count -ne 0)) {
    throw 'The boat boarding position fixture requires both Player 1 and Player 2 positions in sea.'
}
foreach ($position in $testPlayerPositionsBySlot.Values) {
    if ($position -notmatch '^([A-Za-z0-9_]{1,8}):(-?\d+(?:\.\d+)?):(-?\d+(?:\.\d+)?):(-?\d+(?:\.\d+)?):(-?\d+)$') {
        throw 'Player positions must be stage:x:y:z:yaw using numeric world coordinates.'
    }
    foreach ($coordinate in @($Matches[2], $Matches[3], $Matches[4])) {
        $value = [double]::Parse(
            $coordinate,
            [System.Globalization.CultureInfo]::InvariantCulture)
        if ($value -lt -500000 -or $value -gt 500000) {
            throw 'Player position coordinates must be between -500000 and 500000.'
        }
    }
    $testYaw = [long]$Matches[5]
    if ($testYaw -lt -32768 -or $testYaw -gt 32767) {
        throw 'Player position yaw must fit a signed 16-bit angle.'
    }
}
if (-not [string]::IsNullOrWhiteSpace($AdditionalPadScript)) {
    $padEntries = $AdditionalPadScript.Split(',')
    if ($padEntries.Count -gt 64 -or
        @($padEntries | Where-Object {
            $_ -notmatch '^(?:\d+|play\+\d+):(?:0[xX])?[0-9A-Fa-f]+:\d+(?::-?\d+:-?\d+(?::-?\d+:-?\d+(?::\d+)?)?)?$'
        }).Count -ne 0) {
        throw 'AdditionalPadScript must be up to 64 retrace-or-play+offset:buttons:length[:stick_x:stick_y[:cstick_x:cstick_y[:trigger_right]]] entries separated by commas.'
    }
    foreach ($entry in $padEntries) {
        $fields = $entry.Split(':')
        if ($fields.Count -eq 8 -and [long]$fields[7] -gt 255) {
            throw 'AdditionalPadScript trigger_right must be between 0 and 255.'
        }
    }
}
if (-not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) {
    $simulatorPadEntries = $SimulatorGameplayPadScript.Split(',')
    if ($simulatorPadEntries.Count -gt 64 -or
        @($simulatorPadEntries | Where-Object {
            $_ -notmatch '^(?:\d+|play\+\d+):(?:0[xX])?[0-9A-Fa-f]+:\d+(?::-?\d+:-?\d+(?::-?\d+:-?\d+(?::\d+)?)?)?$'
        }).Count -ne 0) {
        throw 'SimulatorPadScript must be up to 64 retrace-or-play+offset:buttons:length[:stick_x:stick_y[:cstick_x:cstick_y[:trigger_right]]] entries separated by commas.'
    }
    foreach ($entry in $simulatorPadEntries) {
        $fields = $entry.Split(':')
        if ($fields.Count -eq 8 -and [long]$fields[7] -gt 255) {
            throw 'SimulatorPadScript trigger_right must be between 0 and 255.'
        }
    }
}
$playerPadScriptsBySlot = @{}
if (-not [string]::IsNullOrWhiteSpace($PlayerPadScripts)) {
    $playerPadScriptAssignments = $PlayerPadScripts.Split(';')
    if ($playerPadScriptAssignments.Count -gt $PlayerCount -or
        @($playerPadScriptAssignments | Where-Object {
            $_ -notmatch '^[1-4]=.+$'
        }).Count -ne 0) {
        throw 'PlayerPadScripts must be semicolon-separated slot=script assignments.'
    }
    foreach ($assignment in $playerPadScriptAssignments) {
        $parts = $assignment -split '=', 2
        $slot = [int]$parts[0]
        if ($slot -gt $PlayerCount) {
            throw 'PlayerPadScripts cannot target a player slot above PlayerCount.'
        }
        if ($playerPadScriptsBySlot.ContainsKey($slot)) {
            throw 'PlayerPadScripts may specify each player slot only once.'
        }
        $entries = $parts[1].Split(',')
        if ($entries.Count -gt 64 -or
            @($entries | Where-Object {
                $_ -notmatch '^(?:\d+|play\+\d+):(?:0[xX])?[0-9A-Fa-f]+:\d+(?::-?\d+:-?\d+(?::-?\d+:-?\d+(?::\d+)?)?)?$'
            }).Count -ne 0) {
            throw 'Each PlayerPadScripts value must contain up to 64 valid retrace-or-play+offset:buttons:length[:stick_x:stick_y[:cstick_x:cstick_y[:trigger_right]]] entries.'
        }
        foreach ($entry in $entries) {
            $fields = $entry.Split(':')
            if ($fields.Count -eq 8 -and [long]$fields[7] -gt 255) {
                throw 'PlayerPadScripts trigger_right must be between 0 and 255.'
            }
        }
        $playerPadScriptsBySlot[$slot] = $parts[1]
    }
}
foreach ($required in @($gamePath, $serverPath, $preparePath)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw "Required package file is missing: $required"
    }
}

$port = if ($Port -gt 0) { [string]$Port } else { '24680' }
$savedServerSettings = Join-Path $env:LOCALAPPDATA 'BlueWake\coop-server.ini'
if ($Port -eq 0 -and
    (Test-Path -LiteralPath $savedServerSettings -PathType Leaf)) {
    foreach ($line in Get-Content -LiteralPath $savedServerSettings) {
        if ($line -match '^port=(\d{1,5})$') { $port = $Matches[1]; break }
    }
}
if ($Port -eq 0) {
    $enteredPort = Read-Host "Local server TCP port [$port]"
    if (-not [string]::IsNullOrWhiteSpace($enteredPort)) { $port = $enteredPort.Trim() }
}
$portNumber = 0
if (-not [int]::TryParse($port, [ref]$portNumber) -or $portNumber -lt 1 -or $portNumber -gt 65535) {
    throw 'Enter a TCP port from 1 to 65535.'
}

# Fail before creating profiles or starting any game when another process owns
# the configured listener. Otherwise the server may fail to bind while this
# harness reads its startup token and accidentally connects to the older server.
$portProbe = [System.Net.Sockets.TcpListener]::new(
    [System.Net.IPAddress]::Any, $portNumber)
$portProbeStarted = $false
try {
    $portProbe.Start()
    $portProbeStarted = $true
} catch {
    $owners = @()
    try {
        $owners = @(Get-NetTCPConnection -LocalPort $portNumber -State Listen `
            -ErrorAction Stop | Select-Object -ExpandProperty OwningProcess -Unique)
    } catch { }
    $ownerText = if ($owners.Count -gt 0) {
        ' PID ' + ($owners -join ', ')
    } else {
        ''
    }
    throw "TCP port $portNumber is already in use or unavailable.$ownerText Choose another port with -Port."
} finally {
    if ($portProbeStarted) { $portProbe.Stop() }
}

Write-Host ''
$settingsRoot = Join-Path $env:LOCALAPPDATA 'BlueWake'
[System.IO.Directory]::CreateDirectory($settingsRoot) | Out-Null
[System.IO.File]::WriteAllText($savedServerSettings, "port=$portNumber`r`n", [System.Text.UTF8Encoding]::new($false))
if ([string]::IsNullOrWhiteSpace($SessionDirectory)) {
    $sessionDirectory = Join-Path $settingsRoot ('Coop\LocalTest-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
    [System.IO.Directory]::CreateDirectory($sessionDirectory) | Out-Null
} else {
    $sessionDirectory = [System.IO.Path]::GetFullPath($SessionDirectory)
    $expectedSessionRoot = [System.IO.Path]::GetFullPath(
        (Join-Path $settingsRoot 'Coop'))
    $expectedPrefix = $expectedSessionRoot.TrimEnd('\') + '\LocalTest-'
    if (-not $sessionDirectory.StartsWith(
            $expectedPrefix, [System.StringComparison]::OrdinalIgnoreCase) -or
        -not (Test-Path -LiteralPath $sessionDirectory -PathType Container) -or
        -not (Test-Path -LiteralPath (Join-Path $sessionDirectory 'players') -PathType Container) -or
        -not (Test-Path -LiteralPath (Join-Path $sessionDirectory 'Simulator') -PathType Container)) {
        throw 'SessionDirectory reuse requires an existing LocalTest folder under the BlueWake Coop data directory, with players and Simulator profiles.'
    }
    Write-Host "Reusing existing disposable profiles and disc caches: $sessionDirectory"
}
$keyDoorRestartCard = $false
if ($TestRemoteBoatBoarding) {
    # Red Lions' retail create handler requires MET_KORL (event bit 0x0F80).
    # Prepare it on a disposable session card so a missing save prerequisite
    # cannot leave both authority shards stuck before the native boarding test.
    $boatCardFixture = Join-Path $sessionDirectory (
        'remote-boat-starting-card-MET_KORL-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff') + '.card')
    $boatCardTool = Join-Path $package 'card_set_event_flag.py'
    if (-not (Test-Path -LiteralPath $boatCardTool -PathType Leaf)) {
        # Also support running directly from this source checkout.
        $boatCardTool = Join-Path $PSScriptRoot '..\..\scripts\card_set_event_flag.py'
    }
    if (-not (Test-Path -LiteralPath $boatCardTool -PathType Leaf)) {
        throw 'Remote-boat test needs card_set_event_flag.py to prepare its disposable MET_KORL starting card.'
    }
    & py -3 $boatCardTool $StartingCard $boatCardFixture 0x0F80 1
    if ($LASTEXITCODE -ne 0 -or
        -not (Test-Path -LiteralPath $boatCardFixture -PathType Leaf)) {
        throw 'Could not create the remote-boat starting card with MET_KORL enabled.'
    }
    $StartingCard = $boatCardFixture
    Write-Host "Remote-boat fixture: enabled MET_KORL (0x0F80) on a session-local copy: $StartingCard"
}
if ($TestSharedDoor) {
    # PREPARE_PLAYER_DATA seeds a new disposable profile from a bundled card
    # or the user's AppData card. Either can contain a previously opened DRC
    # room-10 switch, making a local "active" trace unrelated to this run's
    # relay commit. Pin one source and clear only this door's persisted bit in
    # a session-local copy before any client or simulator receives the card.
    $doorCardSource = $StartingCard
    if ([string]::IsNullOrWhiteSpace($doorCardSource)) {
        $doorCardCandidates = @(
            (Join-Path $package 'coop-starting-card\GZLE01.card'),
            (Join-Path $env:APPDATA 'BlueWake\GZLE01.card')
        )
        $doorCardSource = $doorCardCandidates | Where-Object {
            Test-Path -LiteralPath $_ -PathType Leaf
        } | Select-Object -First 1
    }
    if ([string]::IsNullOrWhiteSpace($doorCardSource) -or
        -not (Test-Path -LiteralPath $doorCardSource -PathType Leaf)) {
        throw 'TestSharedDoor needs a source card. Pass -StartingCard or install the package common card.'
    }
    $doorFixtureCard = Join-Path $sessionDirectory 'shared-door-starting-card.card'
    $doorFixtureTool = Join-Path $PSScriptRoot 'PREPARE_SHARED_DOOR_CARD.py'
    & py -3 $doorFixtureTool $doorCardSource $doorFixtureCard
    if ($LASTEXITCODE -ne 0 -or
        -not (Test-Path -LiteralPath $doorFixtureCard -PathType Leaf)) {
        throw 'Could not create the deterministic clean-closed shared-door card fixture.'
    }
    $StartingCard = $doorFixtureCard
    Write-Host "Shared-door fixture source: $doorCardSource"
    Write-Host 'Shared-door fixture starts closed; verification checks Player 1 injection and Player 2 relay application.'
}
if ($TestSharedKeyDoor -and [string]::IsNullOrWhiteSpace($PlayerWarps)) {
    # DRC start point 0 orders DEFAULT_START (event 51), which the clean test
    # card can leave in demo mode indefinitely. Point 5 reaches the same room
    # in controllable gameplay, so use that verified entry for the real Door10
    # interaction instead of spending the run pressing through the stuck event.
    $cardSource = $StartingCard
    if ([string]::IsNullOrWhiteSpace($cardSource)) {
        $candidates = @(
            (Join-Path $package 'coop-starting-card\GZLE01.card'),
            (Join-Path $env:APPDATA 'BlueWake\GZLE01.card')
        )
        $cardSource = $candidates | Where-Object {
            Test-Path -LiteralPath $_ -PathType Leaf
        } | Select-Object -First 1
    }
    if ([string]::IsNullOrWhiteSpace($cardSource) -or
        -not (Test-Path -LiteralPath $cardSource -PathType Leaf)) {
        throw 'TestSharedKeyDoor needs a source card. Pass -StartingCard or install the package common card.'
    }
    $keyDoorRestartCard = Join-Path $sessionDirectory 'key-door-starting-card.card'
    $restartCardTool = Join-Path $PSScriptRoot 'card_set_restart.py'
    if (-not (Test-Path -LiteralPath $restartCardTool -PathType Leaf)) {
        # Also support running this harness directly from windows/coop-launchers
        # in the source checkout, where the Python utility remains under scripts/.
        $restartCardTool = Join-Path $PSScriptRoot '..\..\scripts\card_set_restart.py'
    }
    & py -3 $restartCardTool $cardSource $keyDoorRestartCard M_NewD2 0 5
    if ($LASTEXITCODE -ne 0) {
        throw 'Could not create the disposable direct-restart keyed-door test card.'
    }
    $StartingCard = $keyDoorRestartCard
    Write-Host 'Keyed-door fixture starts at verified controllable M_NewD2 room 0 point 5 on a disposable card.'
}
$playerProfilesRoot = Join-Path $sessionDirectory 'players'
Write-Host "Preparing $PlayerCount fresh, isolated player profile(s) for this test run."
if ($StartingCard) {
    Write-Host "Using this copied starting card for the disposable profiles: $StartingCard"
}
# An interrupted local test can leave launch.pending in its disposable profile.
# BlueWake then enters safe-mode recovery and overrides the test's explicit mod
# settings, which makes otherwise identical clients fail the relay identity
# check. Clear only these test-profile markers, and only when this package's
# executable is not already running.
$runningPackageGames = @(Get-CimInstance Win32_Process -Filter "Name='BlueWake.exe'" -ErrorAction SilentlyContinue |
    Where-Object {
        -not [string]::IsNullOrWhiteSpace($_.ExecutablePath) -and
        [string]::Equals(
            [System.IO.Path]::GetFullPath($_.ExecutablePath),
            [System.IO.Path]::GetFullPath($gamePath),
            [System.StringComparison]::OrdinalIgnoreCase)
    })
if ($runningPackageGames.Count -gt 0) {
    throw "Cannot prepare local test profiles while this package is running ($gamePath). Close its game windows and retry."
}
for ($slot = 1; $slot -le $PlayerCount; $slot++) {
    $dataDirectory = Join-Path $playerProfilesRoot "Player-$slot"
    & $preparePath -Player ([string]$slot) -DataDirectory $dataDirectory
    if (-not $?) { throw "Player $slot data setup failed; no games were launched." }
    $pendingLaunch = Join-Path $dataDirectory 'launch.pending'
    if (Test-Path -LiteralPath $pendingLaunch -PathType Leaf) {
        Remove-Item -LiteralPath $pendingLaunch -Force
        Write-Host "Cleared stale safe-mode marker from disposable Player $slot test profile."
    }
    $playerCard = if ($PlayerStartingCards) { $PlayerStartingCards[$slot - 1] } else { $StartingCard }
    if ($playerCard) {
        Copy-Item -LiteralPath $playerCard `
            -Destination (Join-Path $dataDirectory 'GZLE01.card') -Force
    }
    # Each isolated profile receives a copy of the host's BlueWake settings.
    # The coop_render launch option participates in the signed game identity,
    # so headless simulators and rendered clients must not inherit different
    # global/profile values when they join the same local test relay.
    $settingsSource = if (-not [string]::IsNullOrWhiteSpace($env:APPDATA)) {
        Join-Path (Join-Path $env:APPDATA 'BlueWake') 'settings.ini'
    } else { $null }
    if ($settingsSource -and (Test-Path -LiteralPath $settingsSource -PathType Leaf)) {
        Copy-Item -LiteralPath $settingsSource `
            -Destination (Join-Path $dataDirectory 'settings.ini') -Force
    }
}
# Seed each headless simulator with the same settings as the rendered player
# profiles. Their identity hash includes BLUEWAKE_OPTIONS, including the
# required coop_render hook option; otherwise the relay rejects valid local
# test clients before gameplay starts.
if ($SimulatorCount -gt 0) {
    $settingsSource = if (-not [string]::IsNullOrWhiteSpace($env:APPDATA)) {
        Join-Path (Join-Path $env:APPDATA 'BlueWake') 'settings.ini'
    } else { $null }
    if ($settingsSource -and (Test-Path -LiteralPath $settingsSource -PathType Leaf)) {
        $simulatorProfiles = @('Simulator')
        for ($index = 1; $index -lt $SimulatorCount; $index++) {
            $simulatorProfiles += "Simulator-$index"
        }
        foreach ($simulatorProfile in $simulatorProfiles) {
            $simulatorProfileDirectory = Join-Path $sessionDirectory $simulatorProfile
            [System.IO.Directory]::CreateDirectory($simulatorProfileDirectory) | Out-Null
            Copy-Item -LiteralPath $settingsSource `
                -Destination (Join-Path $simulatorProfileDirectory 'settings.ini') -Force
        }
    }
}
Write-Host "Disposable test profiles and logs: $sessionDirectory"
if ($TestSharedKeyDoor -and $SimulatorCount -eq 0) {
    Write-Host 'Relay-only keyed-door test: Player 1 performs the retail Door10 interaction; Player 2 receives the shared switch.'
}
if ($TestBoatBoarding) {
    if ($TestRemoteBoatBoarding) {
        Write-Host "Bidirectional cross-boat diagnostic: each client boards the other player's boat, then sends a distinct delayed steering input. Both owner simulators must record rider input and changing paddle-mode boat positions. No ride/status is injected."
    } elseif ($TestBoatBoardingPositionFixture) {
        Write-Host 'Native boat-boarding fixture: each Link is placed once beside its own boat; collision and A-button boarding remain native, with no ride/status injection.'
    } else {
        Write-Host 'Native boat-boarding probe: Links keep the saved in-game spawn; only slot-specific PlayerPadScripts provide movement.'
        Write-Host 'No test warp or position injection is used. The trace reports whether retail boarding actually succeeds.'
    }
    Write-Host "Boat/actor/combat traces: $(Join-Path $sessionDirectory 'Simulator\stderr.log'), $(Join-Path $sessionDirectory 'Simulator-1\stderr.log'), and the Player-1/Player-2 stderr.log files under $playerProfilesRoot"
    Write-Host "Relay trace: $serverLog"
}
$stdoutPath = Join-Path $sessionDirectory 'server-startup.txt'
$stderrPath = Join-Path $sessionDirectory 'server-error.txt'
$serverLog = Join-Path $sessionDirectory 'server.log'
$env:BLUEWAKE_COOP_SERVER_LOG = $serverLog
# Every harness run gets an isolated relay store. Reusing the normal
# per-port store can make a supposedly closed-door fixture start with an old
# completed door record, which invalidates its event-commit assertion.
$stateFileName = if ([string]::IsNullOrWhiteSpace($SessionDirectory)) {
    'server-state.bin'
} else {
    'server-state-reuse-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff') + '.bin'
}
$env:BLUEWAKE_COOP_STATE_FILE = Join-Path $sessionDirectory $stateFileName
$env:BLUEWAKE_COOP_SERVER_TRACE_SHIPS = if ($TestBoatBoarding) { '1' } else { '0' }
$env:BLUEWAKE_COOP_SERVER_TRACE_LIFECYCLE = if ($TestConfirmedDeletion) { '1' } else { '0' }
$env:BLUEWAKE_COOP_SERVER_TRACE_CARRY = if ($TraceCarry) { '1' } else { '0' }
$env:BLUEWAKE_COOP_TRACE_DOOR_TRANSITION = if ($TraceDoorTransition) { '1' } else { '0' }
$coopDiagnosticsRequested = $TraceCoop -or $TraceSharedChest -or $TraceDoors -or $TraceDoorTransition -or
    $TraceCombat -or $TraceMovebox -or $TestBoatBoarding -or
    $TestConfirmedDeletion
$coopTrace = if (-not [string]::IsNullOrWhiteSpace($env:BLUEWAKE_COOP_TRACE)) {
    $env:BLUEWAKE_COOP_TRACE
} elseif ($coopDiagnosticsRequested) { '1' } else { '0' }
$coopTraceTransport = if ($TraceCoop -or $TraceSharedChest -or $TraceDoors -or
    $TraceCombat -or $TraceMovebox -or $TestBoatBoarding -or
    $TestConfirmedDeletion) { '1' } else { '0' }
$server = $null
$simulator = $null
$simulators = [System.Collections.Generic.List[System.Diagnostics.Process]]::new()
$clients = [System.Collections.Generic.List[System.Diagnostics.Process]]::new()
$clientOutputTasks = [System.Collections.Generic.List[System.Threading.Tasks.Task]]::new()
$clientOutputStreams = [System.Collections.Generic.List[System.IO.Stream]]::new()
$launchComplete = $false
$clearDefaultPadInGameplay = $ClearDefaultPadHold -or $VerifyMovement -or $AutoCarryInteract
$effectiveOpeningPadEndFrame = $OpeningPadEndFrame
$openingPadScript = if ($effectiveOpeningPadEndFrame -eq 0) {
    ''
} else {
    @(
        for ($frame = 340; $frame -le $effectiveOpeningPadEndFrame; $frame += 60) {
            "${frame}:0x0100:2"
        }
    ) -join ','
}
$simulatorPadScriptCombined = $openingPadScript
if (-not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) {
    $simulatorPadScriptCombined = if ([string]::IsNullOrWhiteSpace($simulatorPadScriptCombined)) {
        $SimulatorGameplayPadScript
    } else { "$simulatorPadScriptCombined,$SimulatorGameplayPadScript" }
}

try {
    Write-Host "Starting the local relay on 127.0.0.1:$portNumber ..."
    $server = Start-Process -FilePath $serverPath -ArgumentList ([string]$portNumber) `
        -WorkingDirectory $package -PassThru -NoNewWindow `
        -RedirectStandardOutput $stdoutPath -RedirectStandardError $stderrPath

    $token = $null
    $deadline = [DateTime]::UtcNow.AddSeconds(15)
    while ([DateTime]::UtcNow -lt $deadline) {
        if ($server.HasExited) {
            $details = if (Test-Path -LiteralPath $stderrPath) { Get-Content -LiteralPath $stderrPath -Raw } else { '' }
            throw "The relay exited before starting. $details"
        }
        if (Test-Path -LiteralPath $stdoutPath) {
            $startup = Get-Content -LiteralPath $stdoutPath -Raw
            if (-not [string]::IsNullOrWhiteSpace($startup)) {
                $tokenMatch = [regex]::Match(
                    $startup, '(?m)^Session token: ([0-9a-fA-F]{32})\s*$')
                if ($tokenMatch.Success) {
                    $token = $tokenMatch.Groups[1].Value
                    break
                }
            }
        }
        Start-Sleep -Milliseconds 100
    }
    if (-not $token) { throw "The relay did not publish its session token within 15 seconds. See $stderrPath" }

    if ($SimulatorCount -gt 0) {
    $simulatorDataDirectory = Join-Path $sessionDirectory 'Simulator'
    & $preparePath -Player '1' -DataDirectory $simulatorDataDirectory
    if (-not $?) { throw 'Simulator data setup failed; no game was launched.' }
    if ($StartingCard) {
        Copy-Item -LiteralPath $StartingCard `
            -Destination (Join-Path $simulatorDataDirectory 'GZLE01.card') -Force
    }
    $simulatorPendingLaunch = Join-Path $simulatorDataDirectory 'launch.pending'
    if (Test-Path -LiteralPath $simulatorPendingLaunch -PathType Leaf) {
        Remove-Item -LiteralPath $simulatorPendingLaunch -Force
        Write-Host 'Cleared stale safe-mode marker from the disposable simulator test profile.'
    }
    Write-Host 'Starting the headless world simulator (no game window or rendering).'
    $simulatorStart = [System.Diagnostics.ProcessStartInfo]::new()
    $simulatorStart.FileName = $gamePath
    $simulatorStart.WorkingDirectory = $package
    $simulatorStart.UseShellExecute = $false
    if ($modulePath) {
        Add-ProcessStartArgument $simulatorStart '--module'
        Add-ProcessStartArgument $simulatorStart $modulePath
    }
    if ($discPath) {
        Add-ProcessStartArgument $simulatorStart '--disc'
        Add-ProcessStartArgument $simulatorStart $discPath
    }
    $simulatorStart.RedirectStandardOutput = $true
    $simulatorStart.RedirectStandardError = $true
    $simulatorVars = @{
        BLUEWAKE_DATA_DIR = $simulatorDataDirectory
        BLUEWAKE_CARD_PATH = (Join-Path $simulatorDataDirectory 'GZLE01.card')
        BLUEWAKE_SRAM = (Join-Path $simulatorDataDirectory 'sram.bin')
        BLUEWAKE_STATE_DIR = (Join-Path $simulatorDataDirectory 'states')
        DOL_AURORA_CACHE_DIR = $simulatorDataDirectory
        DOL_AURORA_USER_DIR = $simulatorDataDirectory
        BLUEWAKE_RENDERER = 'headless'
        BLUEWAKE_LIVE_PAD = '0'
        BLUEWAKE_COOP_ROLE = 'simulator'
        BLUEWAKE_COOP_SIMULATOR_SHARD = '0'
        BLUEWAKE_COOP_SIMULATOR_FOLLOW_SLOT = '1'
        BLUEWAKE_COOP_ADDRESS = '127.0.0.1'
        BLUEWAKE_COOP_PORT = [string]$portNumber
        BLUEWAKE_COOP_TOKEN = $token
        BLUEWAKE_COOP_ACTORS = $coopActorMode
        BLUEWAKE_COOP_RUNTIME_ACTORS = $coopRuntimeActorMode
        BLUEWAKE_COOP_ACTOR_HEAP = $coopActorHeapMode
        BLUEWAKE_COOP_SAMPLE_TIMING = if ($ProfileCoopActorLookup) { '1' } else { '' }
        BLUEWAKE_COOP_TRACE_TRANSPORT = $coopTraceTransport
        BLUEWAKE_COOP_TRACE = $coopTrace
        BLUEWAKE_COOP_TRACE_WIZZROBE = $(if ($TraceWizzrobe) { '1' } else { '0' })
        BLUEWAKE_COOP_COMBAT_TRACE = $(if ($TraceCombat -or $TestBoatBoarding -or $TestConfirmedDeletion) { '1' } else { '0' })
        # The headless shard owns the authoritative actor world, so retain its
        # carry trace. Interaction presses must originate from the rendered
        # player client; simulator snapshots consume those relayed inputs.
        BLUEWAKE_COOP_TRACE_CARRY = $(if ($TraceCarry) { '1' } else { '0' })
        BLUEWAKE_COOP_ITEM_TRACE = $(if ($TraceCarry) { '1' } else { '0' })
        BLUEWAKE_PAD_CLEAR_DEFAULT_IN_PLAY = if ($ClearDefaultPadHold) { '1' } else { '' }
        BLUEWAKE_PAD_BUTTONS = '0x0100'
        BLUEWAKE_PAD_PULSE_ON_TITLE_READY = '1'
        BLUEWAKE_PAD_PULSE_LENGTH = '2'
        BLUEWAKE_PAD_CONFIRM_EVENT = 'any'
        BLUEWAKE_PAD_SCRIPT = $simulatorPadScriptCombined
        BLUEWAKE_PAD_SCRIPT_ALLOW_IN_PLAY = if (
            -not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) { '1' } else { '' }
        # A headless simulator may still observe a nonzero host pad and latch
        # g_live_takeover. Explicit simulator gameplay scripts must own the
        # controller for the run or host_pad_buttons returns before applying
        # the scheduled interaction (for example, a throw/release press).
        BLUEWAKE_PAD_SCRIPT_FORCE = if (
            -not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) { '1' } else { '' }
        BLUEWAKE_PAD_TRACE = if (
            -not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) { '1' } else { '' }
        BLUEWAKE_TRACE_PAD = if (
            -not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) { '1' } else { '' }
        BLUEWAKE_INPUT_PROBE = $(if ($TraceMovebox -or
            -not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) { '1' } else { '' })
        BLUEWAKE_PLAYER_PROBE = $(if ($TraceMovebox -or
            -not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) { '1' } else { '' })
        BLUEWAKE_MODS = 'betterww'
        BLUEWAKE_COOP_SILENT = '1'
        SDL_AUDIODRIVER = 'dummy'
    }
    if ($NativeRemoteDraw) {
        $simulatorVars.BLUEWAKE_COOP_RENDER_CLONES = '0'
    }
    if ($TestBoatBoarding) {
        # Boat inputs are executed by the authoritative simulator, not by the
        # rendered client. Seed Sail there too so X reaches the retail Sail
        # action instead of testing an empty item slot on the simulation shard.
        $simulatorVars.BLUEWAKE_MOUSE_TEST_ITEM = '0x78@700'
        $simulatorVars.BLUEWAKE_MOUSE_TEST_ITEM_PERSIST = '1'
        $simulatorVars.BLUEWAKE_PAD_SCRIPT_BOAT_TEST = '1'
    }
    if ($TraceMovebox) {
        # The headless simulator must stop replaying the title-confirm A input
        # after gameplay starts; otherwise it can interrupt Link's native
        # push/pull wait state while the owner sends directional input.
        $simulatorVars.BLUEWAKE_PAD_SCRIPT_BOAT_TEST = '1'
    }
    if ($TestBoatBoardingPositionFixture) {
        # The native position helper resolves this shard's own Red Lions,
        # aligns its followed Link, and schedules the retail FALL transition.
        $simulatorVars.BLUEWAKE_TEST_PLAYER_NEAR_OWN_SHIP = '1'
        # The regular opener A pulses finish before the fixture places Link.
        # Allow the runtime's short native A edge after FALL setup instead.
        $simulatorVars.BLUEWAKE_TEST_ALLOW_BOAT_JUMP = '1'
    }
    if ($TestRemoteBoatBoarding) {
        # Keep Player 1's authority shard at the same cross-boat anchor as its
        # rendered client. The client alone performs the native boarding; the
        # simulator consumes the resulting relay assignment without generating
        # a duplicate boarding attempt.
        $simulatorVars.BLUEWAKE_TEST_PLAYER_NEAR_SHIP_OWNER = '2'
        $simulatorVars.BLUEWAKE_TEST_PLAYER_POSITION_SLOT = '1'
        $simulatorVars.BLUEWAKE_TEST_ALLOW_BOAT_JUMP = '0'
    }
    if ($TraceSharedChest) {
        $simulatorVars.BLUEWAKE_TRACE_SHARED_TBOX = '1'
    }
    if ($testPlayerPositionsBySlot.ContainsKey(1) -and
        -not $TestRemoteBoatBoarding) {
        $simulatorVars.BLUEWAKE_TEST_PLAYER_POSITION =
            $testPlayerPositionsBySlot[1]
        $simulatorVars.BLUEWAKE_TEST_PLAYER_POSITION_SLOT = '1'
        if ($TestBoatBoardingAfterCameraEvent) {
            $simulatorVars.BLUEWAKE_TEST_PLAYER_POSITION_AFTER_RETRACE = '900'
        } elseif ($TestPlayerPositionAfterRetrace -gt 0) {
            $simulatorVars.BLUEWAKE_TEST_PLAYER_POSITION_AFTER_RETRACE =
                [string]$TestPlayerPositionAfterRetrace
            if ($TestPlayerPositionHoldRetraces -gt 0) {
                $simulatorVars.BLUEWAKE_TEST_PLAYER_POSITION_HOLD_RETRACES =
                    [string]$TestPlayerPositionHoldRetraces
            }
        }
    }
    if (-not $PlayerOnlyTestWarp) {
        $simulatorWarp = if ($playerWarpsBySlot.ContainsKey(1)) {
            $playerWarpsBySlot[1]
        } else {
            $TestWarp
        }
        if (-not [string]::IsNullOrWhiteSpace($simulatorWarp)) {
            $simulatorVars.BLUEWAKE_TEST_WARP = $simulatorWarp
        }
    }
    foreach ($name in $simulatorVars.Keys) {
        $simulatorStart.EnvironmentVariables[$name] = [string]$simulatorVars[$name]
    }
    $simulator = [System.Diagnostics.Process]::Start($simulatorStart)
    if ($null -eq $simulator) { throw 'Could not start the headless simulator.' }
    $simulators.Add($simulator)
    foreach ($outputName in @('stdout', 'stderr')) {
        $outputPath = Join-Path $simulatorDataDirectory "${outputName}.log"
        $outputStream = [System.IO.File]::Open($outputPath,
            [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write,
            [System.IO.FileShare]::Read)
        $clientOutputStreams.Add($outputStream)
        $reader = if ($outputName -eq 'stdout') {
            $simulator.StandardOutput
        } else {
            $simulator.StandardError
        }
        $clientOutputTasks.Add($reader.BaseStream.CopyToAsync($outputStream))
    }
    $simulatorAdmitted = $false
    $simulatorDeadline = [DateTime]::UtcNow.AddSeconds(300)
    while ([DateTime]::UtcNow -lt $simulatorDeadline) {
        if ($simulator.HasExited) {
            throw "The headless simulator exited during startup. Check $simulatorDataDirectory."
        }
        $serverText = if (Test-Path -LiteralPath $serverLog) {
            Get-Content -LiteralPath $serverLog -Raw
        } else { '' }
        if ($serverText -match 'Headless simulator admitted as separate fifth role' -or
            $serverText -match 'Headless simulator shard \d+ admitted\.') {
            $simulatorAdmitted = $true
            break
        }
        Start-Sleep -Milliseconds 500
    }
    if (-not $simulatorAdmitted) {
        throw "Headless simulator did not join within five minutes. Check $serverLog and $simulatorDataDirectory."
    }
    }

    for ($shard = 1; $shard -lt $SimulatorCount; $shard++) {
        $shardDataDirectory = Join-Path $sessionDirectory "Simulator-$shard"
        & $preparePath -Player '1' -DataDirectory $shardDataDirectory
        if (-not $?) { throw "Simulator shard $shard data setup failed." }
        if ($StartingCard) {
            Copy-Item -LiteralPath $StartingCard `
                -Destination (Join-Path $shardDataDirectory 'GZLE01.card') -Force
        }
        # A prior forced stop can leave BlueWake's crash-recovery marker in
        # this shard profile. Clear it before launch, just as for the primary
        # simulator, or safe mode disables the co-op module for this shard.
        $shardPendingLaunch = Join-Path $shardDataDirectory 'launch.pending'
        if (Test-Path -LiteralPath $shardPendingLaunch -PathType Leaf) {
            Remove-Item -LiteralPath $shardPendingLaunch -Force
            Write-Host "Cleared stale safe-mode marker from disposable simulator shard $shard test profile."
        }
        $shardStart = [System.Diagnostics.ProcessStartInfo]::new()
        $shardStart.FileName = $gamePath
        $shardStart.WorkingDirectory = $package
        $shardStart.UseShellExecute = $false
        if ($modulePath) {
            Add-ProcessStartArgument $shardStart '--module'
            Add-ProcessStartArgument $shardStart $modulePath
        }
        if ($discPath) {
            Add-ProcessStartArgument $shardStart '--disc'
            Add-ProcessStartArgument $shardStart $discPath
        }
        $shardStart.RedirectStandardOutput = $true
        $shardStart.RedirectStandardError = $true
        $shardVars = @{
            BLUEWAKE_DATA_DIR = $shardDataDirectory
            BLUEWAKE_CARD_PATH = (Join-Path $shardDataDirectory 'GZLE01.card')
            BLUEWAKE_SRAM = (Join-Path $shardDataDirectory 'sram.bin')
            BLUEWAKE_STATE_DIR = (Join-Path $shardDataDirectory 'states')
            DOL_AURORA_CACHE_DIR = $shardDataDirectory
            DOL_AURORA_USER_DIR = $shardDataDirectory
            BLUEWAKE_RENDERER = 'headless'
            BLUEWAKE_LIVE_PAD = '0'
            BLUEWAKE_COOP_ROLE = 'simulator'
            BLUEWAKE_COOP_SIMULATOR_SHARD = [string]$shard
            BLUEWAKE_COOP_SIMULATOR_FOLLOW_SLOT = [string]($shard + 1)
            BLUEWAKE_COOP_ADDRESS = '127.0.0.1'
            BLUEWAKE_COOP_PORT = [string]$portNumber
            BLUEWAKE_COOP_TOKEN = $token
            BLUEWAKE_COOP_ACTORS = $coopActorMode
            BLUEWAKE_COOP_RUNTIME_ACTORS = $coopRuntimeActorMode
            BLUEWAKE_COOP_ACTOR_HEAP = $coopActorHeapMode
            BLUEWAKE_COOP_SAMPLE_TIMING = if ($ProfileCoopActorLookup) { '1' } else { '' }
            BLUEWAKE_COOP_IDENTITY_TRACE = '1'
            BLUEWAKE_COOP_TRACE_TRANSPORT = $coopTraceTransport
            BLUEWAKE_COOP_TRACE = $coopTrace
            BLUEWAKE_COOP_TRACE_PROGRESS_APPLY = $(if ($TraceProgressApply) { '1' } else { '0' })
            BLUEWAKE_COOP_TRACE_DOOR_TRANSITION = $(if ($TraceDoorTransition) { '1' } else { '0' })
            BLUEWAKE_COOP_TRACE_WIZZROBE = $(if ($TraceWizzrobe) { '1' } else { '0' })
            BLUEWAKE_COOP_COMBAT_TRACE = $(if ($TraceCombat -or $TestBoatBoarding -or $TestConfirmedDeletion) { '1' } else { '0' })
            BLUEWAKE_PAD_BUTTONS = '0x0100'
            BLUEWAKE_PAD_PULSE_ON_TITLE_READY = '1'
            BLUEWAKE_PAD_PULSE_LENGTH = '2'
            BLUEWAKE_PAD_CONFIRM_EVENT = 'any'
            BLUEWAKE_PAD_SCRIPT = $simulatorPadScriptCombined
            BLUEWAKE_PAD_SCRIPT_ALLOW_IN_PLAY = if (
                -not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) { '1' } else { '' }
            BLUEWAKE_PAD_SCRIPT_FORCE = if (
                -not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) { '1' } else { '' }
            BLUEWAKE_PAD_TRACE = if (
                -not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) { '1' } else { '' }
            BLUEWAKE_TRACE_PAD = if (
                -not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) { '1' } else { '' }
            BLUEWAKE_INPUT_PROBE = $(if ($TraceMovebox -or
                -not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) { '1' } else { '' })
            BLUEWAKE_PLAYER_PROBE = $(if ($TraceMovebox -or
                -not [string]::IsNullOrWhiteSpace($SimulatorGameplayPadScript)) { '1' } else { '' })
            BLUEWAKE_MODS = 'betterww'
            BLUEWAKE_COOP_SILENT = '1'
            SDL_AUDIODRIVER = 'dummy'
        }
        $followSlot = $shard + 1
        if ($TestBoatBoarding) {
            # Each shard owns its followed player's native world state; mirror
            # the test Sail and local opener into that shard as well as the
            # rendered client.
            $shardVars.BLUEWAKE_MOUSE_TEST_ITEM = '0x78@700'
            $shardVars.BLUEWAKE_MOUSE_TEST_ITEM_PERSIST = '1'
            $shardVars.BLUEWAKE_PAD_SCRIPT_BOAT_TEST = '1'
        }
        if ($TraceMovebox) {
            $shardVars.BLUEWAKE_PAD_SCRIPT_BOAT_TEST = '1'
        }
        if ($TestBoatBoardingPositionFixture) {
            $shardVars.BLUEWAKE_TEST_PLAYER_NEAR_OWN_SHIP = '1'
            $shardVars.BLUEWAKE_TEST_ALLOW_BOAT_JUMP = '1'
        }
        if ($TestRemoteBoatBoarding) {
            $oppositeBoatOwner = if ($followSlot -eq 1) { 2 } else { 1 }
            # Keep each authority shard's followed Link at the same cross-boat
            # anchor as its rendered client. Native boarding stays client-only;
            # the simulator consumes the resulting relay assignment.
            $shardVars.BLUEWAKE_TEST_PLAYER_NEAR_SHIP_OWNER = [string]$oppositeBoatOwner
            $shardVars.BLUEWAKE_TEST_PLAYER_POSITION_SLOT = [string]$followSlot
            $shardVars.BLUEWAKE_TEST_ALLOW_BOAT_JUMP = '0'
        }
        if ($TraceSharedChest) {
            $shardVars.BLUEWAKE_TRACE_SHARED_TBOX = '1'
        }
        if ($testPlayerPositionsBySlot.ContainsKey($followSlot)) {
            $shardVars.BLUEWAKE_TEST_PLAYER_POSITION =
                $testPlayerPositionsBySlot[$followSlot]
            $shardVars.BLUEWAKE_TEST_PLAYER_POSITION_SLOT = [string]$followSlot
            if ($TestBoatBoardingAfterCameraEvent) {
                $shardVars.BLUEWAKE_TEST_PLAYER_POSITION_AFTER_RETRACE = '900'
            } elseif ($TestPlayerPositionAfterRetrace -gt 0) {
                $shardVars.BLUEWAKE_TEST_PLAYER_POSITION_AFTER_RETRACE =
                    [string]$TestPlayerPositionAfterRetrace
                if ($TestPlayerPositionHoldRetraces -gt 0) {
                    $shardVars.BLUEWAKE_TEST_PLAYER_POSITION_HOLD_RETRACES =
                        [string]$TestPlayerPositionHoldRetraces
                }
            }
        }
        if (-not $PlayerOnlyTestWarp) {
            $shardWarp = if ($playerWarpsBySlot.ContainsKey($followSlot)) {
                $playerWarpsBySlot[$followSlot]
            } else {
                $TestWarp
            }
            if (-not [string]::IsNullOrWhiteSpace($shardWarp)) {
                $shardVars.BLUEWAKE_TEST_WARP = $shardWarp
            }
        }
        foreach ($name in $shardVars.Keys) {
            $shardStart.EnvironmentVariables[$name] = [string]$shardVars[$name]
        }
        $shardProcess = [System.Diagnostics.Process]::Start($shardStart)
        if ($null -eq $shardProcess) { throw "Could not start simulator shard $shard." }
        $simulators.Add($shardProcess)
        foreach ($outputName in @('stdout', 'stderr')) {
            $outputPath = Join-Path $shardDataDirectory "${outputName}.log"
            $outputStream = [System.IO.File]::Open($outputPath,
                [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write,
                [System.IO.FileShare]::Read)
            $clientOutputStreams.Add($outputStream)
            $reader = if ($outputName -eq 'stdout') {
                $shardProcess.StandardOutput
            } else {
                $shardProcess.StandardError
            }
            $clientOutputTasks.Add($reader.BaseStream.CopyToAsync($outputStream))
        }
        Write-Host "Started headless simulator shard $shard; it follows Player $($shard + 1)."
        $shardDeadline = [DateTime]::UtcNow.AddSeconds(30)
        $shardAdmitted = $false
        while ([DateTime]::UtcNow -lt $shardDeadline) {
            if ($shardProcess.HasExited) {
                throw "Simulator shard $shard exited during startup. Check $shardDataDirectory."
            }
            $serverText = if (Test-Path -LiteralPath $serverLog) {
                Get-Content -LiteralPath $serverLog -Raw
            } else { '' }
            if ($serverText -match "Headless simulator shard $shard admitted\.") {
                $shardAdmitted = $true
                break
            }
            Start-Sleep -Milliseconds 250
        }
        if (-not $shardAdmitted) {
            throw "Simulator shard $shard was not admitted within 30 seconds. Check $serverLog."
        }
    }

    if ($SimulatorCount -gt 0) {
        Write-Host "$SimulatorCount simulator shard(s) admitted. Starting $PlayerCount muted rendered client(s)."
    } else {
        Write-Host "No headless simulator. Starting $PlayerCount muted rendered client(s) against the relay."
    }
    if ($NativeRemoteDraw) {
        Write-Host 'A/B mode: native remote Link draw enabled; pose-clone drawing disabled.'
    }
    if ($SimulatorCount -gt 0) {
        Write-Host 'Simulator shard N follows Player N+1; a fifth capable PC remains the intended dedicated-host setup.'
    }
    $launchTimes = @{}
    for ($slot = 1; $slot -le $PlayerCount; $slot++) {
        $dataDirectory = Join-Path $playerProfilesRoot "Player-$slot"
        $launchTimes[$slot] = Get-Date
        $start = [System.Diagnostics.ProcessStartInfo]::new()
        $start.FileName = $gamePath
        $start.WorkingDirectory = $package
        $start.UseShellExecute = $false
        if ($modulePath) {
            Add-ProcessStartArgument $start '--module'
            Add-ProcessStartArgument $start $modulePath
        }
        if ($discPath) {
            Add-ProcessStartArgument $start '--disc'
            Add-ProcessStartArgument $start $discPath
        }
        $start.RedirectStandardOutput = $true
        $start.RedirectStandardError = $true
        $playerPadScript = $openingPadScript
        if ($VerifyMovement) {
            # Give each owner a distinct axis/direction after the shared
            # opener, so the relay log can detect cross-wired player input.
            # Keep this opt-in; ordinary local sessions remain controllable.
            # Wait for slow local clients to finish creating the gameplay
            # player actor. A pulse at play+20 can be consumed during the
            # scene handoff, before Player 1 publishes a valid input state.
            $movementOffset = 180 + ($slot - 1) * 45
            $stickX = switch ($slot) {
                2 { 54 }
                4 { -54 }
                default { 0 }
            }
            $stickY = switch ($slot) {
                1 { 54 }
                3 { -54 }
                default { 0 }
            }
            $movementEntry = "play+${movementOffset}:0:36:${stickX}:${stickY}"
            $playerPadScript = if ([string]::IsNullOrWhiteSpace($playerPadScript)) {
                $movementEntry
            } else { "$playerPadScript,$movementEntry" }
        }
        if (-not [string]::IsNullOrWhiteSpace($AdditionalPadScript)) {
            $playerPadScript = if ([string]::IsNullOrWhiteSpace($playerPadScript)) {
                $AdditionalPadScript
            } else { "$playerPadScript,$AdditionalPadScript" }
        }
        if ($playerPadScriptsBySlot.ContainsKey($slot)) {
            $slotPadScript = $playerPadScriptsBySlot[$slot]
            $playerPadScript = if ([string]::IsNullOrWhiteSpace($playerPadScript)) {
                $slotPadScript
            } else { "$playerPadScript,$slotPadScript" }
        }
        if ($TestRemoteBoatBoarding -and
            -not $playerPadScriptsBySlot.ContainsKey($slot)) {
            # Both riders board the other player's boat, then send distinct
            # stick directions. X selects the seeded Sail after boarding; no
            # later A edge releases the server's rider-to-boat assignment.
            $steerX = if ($slot -eq 1) { 0 } else { 100 }
            $steerY = if ($slot -eq 1) { 100 } else { 0 }
            $boardThenSteer = "play+900:0x0400:30,play+650:0:2400:${steerX}:${steerY}:0:0:255"
            $playerPadScript = if ([string]::IsNullOrWhiteSpace($playerPadScript)) {
                $boardThenSteer
            } else { "$playerPadScript,$boardThenSteer" }
        }
        $vars = @{
            BLUEWAKE_DATA_DIR = $dataDirectory
            BLUEWAKE_CARD_PATH = (Join-Path $dataDirectory 'GZLE01.card')
            BLUEWAKE_SRAM = (Join-Path $dataDirectory 'sram.bin')
            BLUEWAKE_STATE_DIR = (Join-Path $dataDirectory 'states')
            # Capture the renderer's own output on Player 1 during a keyed
            # room transition. Compare this PPM to the actual window capture
            # to separate a black render target from a window/presentation
            # problem. Keep captures slot-local to avoid cross-process races.
            BLUEWAKE_CAPTURE_OPENING_FRAME = if (
                $TestSharedKeyDoor -and $slot -eq 1
            ) { Join-Path $dataDirectory 'door-render-frame.ppm' } elseif (
                $CaptureCarryVisual -and $slot -eq 2
            ) { Join-Path $dataDirectory 'remote-carry-frame.ppm' } elseif (
                $TestRemoteBoatBoarding
            ) { Join-Path $dataDirectory 'remote-boat-render-frame.ppm' } else { '' }
            BLUEWAKE_CAPTURE_RETRACE = if (
                $TestSharedKeyDoor -and $slot -eq 1
            ) { '1800' } elseif (
                $CaptureCarryVisual -and $slot -eq 2
            ) { '1050' } elseif (
                $TestRemoteBoatBoarding
            ) { '2700' } else { '' }
            BLUEWAKE_CAPTURE_INTERVAL = if (
                $TestSharedKeyDoor -and $slot -eq 1
            ) { '120' } else { '' }
            DOL_AURORA_CACHE_DIR = $dataDirectory
            DOL_AURORA_USER_DIR = $dataDirectory
            BLUEWAKE_LIVE_PAD = $(if ($EnableLiveInput) { '1' } else { '0' })
            BLUEWAKE_COOP_ADDRESS = '127.0.0.1'
            BLUEWAKE_COOP_PORT = [string]$portNumber
            BLUEWAKE_COOP_SLOT = [string]$slot
            BLUEWAKE_COOP_TOKEN = $token
            BLUEWAKE_MOUSE_TEST_ITEM = if ($TestBraceletGrantPlayer -eq $slot) { '0x28@900' } else { '' }
            BLUEWAKE_COOP_ACTORS = if ([string]::IsNullOrWhiteSpace($env:BLUEWAKE_COOP_ACTORS)) { '1' } else { $env:BLUEWAKE_COOP_ACTORS }
            BLUEWAKE_COOP_RUNTIME_ACTORS = if ([string]::IsNullOrWhiteSpace($env:BLUEWAKE_COOP_RUNTIME_ACTORS)) { '1' } else { $env:BLUEWAKE_COOP_RUNTIME_ACTORS }
            BLUEWAKE_COOP_ACTOR_HEAP = if ([string]::IsNullOrWhiteSpace($env:BLUEWAKE_COOP_ACTOR_HEAP)) { 'extended' } else { $env:BLUEWAKE_COOP_ACTOR_HEAP }
            BLUEWAKE_COOP_SAMPLE_TIMING = if ($ProfileCoopActorLookup) { '1' } else { '' }
            BLUEWAKE_COOP_IDENTITY_TRACE = '1'
            BLUEWAKE_COOP_TRACE_TRANSPORT = $coopTraceTransport
            BLUEWAKE_COOP_TRACE = $coopTrace
            BLUEWAKE_COOP_TRACE_PROGRESS_APPLY = $(if ($TraceProgressApply) { '1' } else { '0' })
            BLUEWAKE_COOP_TRACE_WIZZROBE = $(if ($TraceWizzrobe) { '1' } else { '0' })
            BLUEWAKE_COOP_COMBAT_TRACE = $(if ($TraceCombat -or $TestConfirmedDeletion) { '1' } else { '0' })
            BLUEWAKE_COOP_TRACE_CARRY = $(if ($TraceCarry) { '1' } else { '0' })
            BLUEWAKE_COOP_ITEM_TRACE = $(if ($TraceCarry) { '1' } else { '0' })
            # Only the configured carrier should press A during the carry
            # probe. Enabling this on every client makes Player 2 run the
            # same pickup/throw sequence and invalidates the observer trace.
            BLUEWAKE_TEST_CARRY_AUTO_INTERACT = if ($AutoCarryInteract -and $slot -eq 1) { '1' } else { '' }
            # Keep the default A input available to configure and drive the
            # file/title startup sequence. Clear only the held fallback after
            # the play scene so scheduled interaction presses have a clean edge.
            # BLUEWAKE_WARP_FILE generates its own edge-triggered A pulses.
            # A permanently held fallback A prevents fresh file-select edges.
            BLUEWAKE_PAD_BUTTONS = if ($TestSharedKeyDoor) { '' } else { '0x0100' }
            BLUEWAKE_PAD_CLEAR_DEFAULT_IN_PLAY = if (
                $ClearDefaultPadHold -or ($AutoCarryInteract -and $slot -eq 1)
            ) { '1' } else { '' }
            BLUEWAKE_PAD_SCRIPT_ALLOW_IN_PLAY = if (
                # The carry probe uses its own prompt-driven A press for
                # Player 1. Keep explicit play-relative entries available so
                # follow-up carry actions (such as a throw) can run. The host
                # filters absolute opener inputs once gameplay starts.
                $clearDefaultPadInGameplay -and
                -not [string]::IsNullOrWhiteSpace($playerPadScript)
            ) { '1' } else { '' }
            # The keyed-door run has its own delayed A edge. A title-ready A
            # pulse can open or cross the door before the disposable key
            # fixture is installed.
            BLUEWAKE_PAD_PULSE_ON_TITLE_READY = if ($TestSharedKeyDoor) { '' } else { '1' }
            BLUEWAKE_PAD_PULSE_LENGTH = '2'
            BLUEWAKE_PAD_CONFIRM_EVENT = if (
                $TestSharedKeyDoor -or $ClearDefaultPadHold -or
                ($AutoCarryInteract -and $slot -eq 1)
            ) { '' } else { 'any' }
            BLUEWAKE_PAD_SCRIPT = $playerPadScript
            BLUEWAKE_PAD_SCRIPT_BOAT_TEST = $(if ($TestBoatBoarding -or $TraceMovebox) { '1' } else { '0' })
            BLUEWAKE_COOP_SILENT = '1'
            SDL_AUDIODRIVER = 'dummy'
            DOL_AURORA_FRAME_INTERP = '0'
            BLUEWAKE_MODS = 'betterww'
        }
        if ($TestRemoteBoatBoarding -and $slot -eq 2) {
            # The authority shard already aims its followed Link at Player 1's
            # ship. The rendered Player 2 client must run the same fixture so
            # retail collision/checkJumpRideShip can prove the reciprocal
            # boarding attempt in that actual client process too.
            $vars.BLUEWAKE_TEST_PLAYER_NEAR_SHIP_OWNER = '1'
            $vars.BLUEWAKE_TEST_PLAYER_POSITION_SLOT = '2'
            $vars.BLUEWAKE_TEST_ALLOW_BOAT_JUMP = '1'
        }
        if ($slot -eq $TestPlayerTargetPlayer -and
            -not [string]::IsNullOrWhiteSpace($TestPlayerTarget)) {
            # Movement originates at the rendered local player. The headless
            # shard consumes this player's relayed input, so configure the
            # route on the selected rendered client, not only on a simulator.
            $targetCoordinates = $TestPlayerTarget.Split(':')
            $vars.BLUEWAKE_PAD_PLAYER_TARGET_X = $targetCoordinates[0]
            $vars.BLUEWAKE_PAD_PLAYER_TARGET_Z = $targetCoordinates[1]
            $vars.BLUEWAKE_PAD_PLAYER_STICK_LENGTH = [string]$TestPlayerTargetLength
            $vars.BLUEWAKE_PAD_PLAYER_START_AFTER = [string](
                $TestPlayerPositionAfterRetrace + $TestPlayerPositionHoldRetraces + 120)
        }
        if (-not $DisablePlayerProbe) {
            $vars.BLUEWAKE_PLAYER_PROBE = '1'
        }
        if ($TraceMovebox) {
            $vars.BLUEWAKE_INPUT_PROBE = '1'
        }
        if ($NativeRemoteDraw) {
            $vars.BLUEWAKE_COOP_RENDER_CLONES = '0'
        }
        if ($testPlayerPositionsBySlot.ContainsKey($slot)) {
        $vars.BLUEWAKE_TEST_PLAYER_POSITION = $testPlayerPositionsBySlot[$slot]
            $vars.BLUEWAKE_TEST_PLAYER_POSITION_SLOT = [string]$slot
            if ($TestBoatBoardingAfterCameraEvent) {
                $vars.BLUEWAKE_TEST_PLAYER_POSITION_AFTER_RETRACE = '900'
            } elseif ($TestSharedKeyDoor -and $slot -eq 1) {
                # Don't let room initialization overwrite the test placement:
                # the event-mode gate also waits for the transition to end.
                $vars.BLUEWAKE_TEST_PLAYER_POSITION_AFTER_RETRACE = '1600'
                  # Keep Link at the doorway for the native key interaction,
                  # then release the fixture as soon as the retail transition
                  # changes rooms so the test cannot pull Link back into a void.
                $vars.BLUEWAKE_TEST_PLAYER_POSITION_HOLD_RETRACES = '4200'
                  $vars.BLUEWAKE_TEST_POSITION_STOP_ON_ROOM_CHANGE = '1'
            } elseif ($TraceSharedChest -and $slot -eq 1) {
                # The chest probe uses a one-shot spawn correction, then keeps
                # Link at that test position while the scripted entry event
                # finishes and the interaction inputs run. Honor an explicit
                # longer fixture hold; retain the short default for trace-only
                # runs that do not request one.
                $vars.BLUEWAKE_TEST_PLAYER_POSITION_AFTER_RETRACE = '1600'
                $vars.BLUEWAKE_TEST_PLAYER_POSITION_HOLD_RETRACES = if (
                    $TestPlayerPositionHoldRetraces -gt 0) {
                    [string]$TestPlayerPositionHoldRetraces
                } else {
                    '600'
                }
            } elseif ($TestPlayerPositionAfterRetrace -gt 0) {
                $vars.BLUEWAKE_TEST_PLAYER_POSITION_AFTER_RETRACE =
                    [string]$TestPlayerPositionAfterRetrace
                if ($TestPlayerPositionHoldRetraces -gt 0) {
                    $vars.BLUEWAKE_TEST_PLAYER_POSITION_HOLD_RETRACES =
                        [string]$TestPlayerPositionHoldRetraces
                }
            } elseif ($TestPlayerPositionHoldRetraces -gt 0) {
                # Keep a targeted combat/interaction fixture stable long
                # enough for scripted inputs and remote snapshots to settle.
                $vars.BLUEWAKE_TEST_PLAYER_POSITION_HOLD_RETRACES =
                    [string]$TestPlayerPositionHoldRetraces
            }
        }
        if ($TestSharedChest -and $slot -eq 1) {
            # Mutate only Player 1's disposable runtime save. The same frame
            # must carry the new chest bit through the relay to Player 2 and
            # the headless simulator, both of which already loaded the chest.
            $vars.BLUEWAKE_TEST_SHARED_TBOX = '1'
        }
        if ($TestSharedDoor -or $TestSharedKeyDoor) {
            $vars.BLUEWAKE_TRACE_SHARED_DOOR = '1'
            if ($TestSharedKeyDoor) {
                # Distinguish test-script input from button state actually
                # delivered through the retail SI poll path on the next run.
                $vars.BLUEWAKE_TRACE_PAD = '1'
                $vars.BLUEWAKE_PAD_TRACE = '1'
                $vars.BLUEWAKE_COOP_TRACE_DOOR_TRANSITION = if ($TraceDoorTransition) { '1' } else { '0' }
            }
            if ($slot -eq 1) {
                $vars.BLUEWAKE_TEST_SHARED_DOOR = if ($TestSharedKeyDoor) {
                    'physical'
                } else { '1' }
            }
        }
        if ($TraceSharedChest) {
            $vars.BLUEWAKE_TRACE_SHARED_TBOX = '1'
        }
        if ($ForcePadScript) {
            $vars.BLUEWAKE_PAD_SCRIPT_FORCE = '1'
        }
        if ($TestBoatBoarding) {
            # Capture the guest's CPAD trigger edge as well as the local
            # client-owned boat state around any scripted X press. Seed Sail
            # into X at the first gameplay Link update (after the title and
            # before the native boarding/X inputs). A retrace-1 grant is too
            # early: it lands on the title actor and is lost on scene load.
            $vars.BLUEWAKE_INPUT_PROBE = '1'
            $vars.BLUEWAKE_MOUSE_TEST_ITEM = '0x78@700'
            $vars.BLUEWAKE_MOUSE_TEST_ITEM_PERSIST = '1'
        }
        if ($TestBoatBoardingPositionFixture) {
            # The rendered process uses the same local positioning/fall setup
            # as its owner simulator so native boarding can be compared in
            # both views.
            $vars.BLUEWAKE_TEST_PLAYER_NEAR_OWN_SHIP = '1'
            $vars.BLUEWAKE_TEST_ALLOW_BOAT_JUMP = '1'
        }
        if ($TestRemoteBoatBoarding) {
            if ($slot -eq 1) {
                # Resolve Player 2's boat from Player 1's authoritative frame
                # so this one client transform is the source followed by the
                # headless simulator. Its replica transform is checked before
                # the native fall/boarding attempt begins.
                $vars.BLUEWAKE_TEST_PLAYER_NEAR_SHIP_OWNER = '2'
                $vars.BLUEWAKE_TEST_PLAYER_POSITION_SLOT = '1'
                $vars.BLUEWAKE_TEST_ALLOW_BOAT_JUMP = '1'
            } elseif ($slot -eq 2) {
                # Symmetric cross-boat fixture: Player 2 uses Player 1's
                # authoritative boat pose and can board it through retail.
                $vars.BLUEWAKE_TEST_PLAYER_NEAR_SHIP_OWNER = '1'
                $vars.BLUEWAKE_TEST_PLAYER_POSITION_SLOT = '2'
                $vars.BLUEWAKE_TEST_ALLOW_BOAT_JUMP = '1'
            }
        }
        $slotWarp = $null
        if (-not [string]::IsNullOrWhiteSpace($PlayerWarps)) {
            foreach ($assignment in $PlayerWarps.Split(';')) {
                $parts = $assignment.Split('=', 2)
                if ([int]$parts[0] -eq $slot) { $slotWarp = $parts[1]; break }
            }
        }
        if (-not [string]::IsNullOrWhiteSpace($slotWarp)) {
            $vars.BLUEWAKE_TEST_WARP = $slotWarp
        } elseif (-not [string]::IsNullOrWhiteSpace($TestWarp)) {
            $vars.BLUEWAKE_TEST_WARP = $TestWarp
        }
        foreach ($name in $vars.Keys) { $start.EnvironmentVariables[$name] = [string]$vars[$name] }
        $client = [System.Diagnostics.Process]::Start($start)
        if ($null -eq $client) { throw "Could not start Player $slot." }
        $clients.Add($client)
        # Drain both pipes continuously. Inheriting a shared terminal pipe can
        # block all game threads when its reader stops keeping up, which
        # then looks like a network barrier freeze. CopyToAsync runs without
        # PowerShell event callbacks or a UI/terminal reader.
        foreach ($outputName in @('stdout', 'stderr')) {
            $outputPath = Join-Path $dataDirectory "${outputName}.log"
            $outputStream = [System.IO.File]::Open($outputPath,
                [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write,
                [System.IO.FileShare]::Read)
            $clientOutputStreams.Add($outputStream)
            $reader = if ($outputName -eq 'stdout') { $client.StandardOutput } else { $client.StandardError }
            $clientOutputTasks.Add($reader.BaseStream.CopyToAsync($outputStream))
        }
        Write-Host "Player $slot launched."
        if ($slot -lt $PlayerCount) { Start-Sleep -Seconds 2 }
    }

    Write-Host 'Waiting for all clients to finish boot and reach the relay...'
    if ($TestConfirmedDeletion) {
        Write-Host 'Manual deletion smoke: Player 1 is the simulator-followed attacker; Player 2 is the remote observer.'
        Write-Host 'In Player 1, find a Bokoblin in M_NewD2 room 0 and attack it normally until it dies. Do not use scripted inputs or test-only actor removal.'
        Write-Host "Evidence logs: $(Join-Path $sessionDirectory 'Simulator\stderr.log') and $(Join-Path $playerProfilesRoot 'Player-2\stderr.log')"
        Write-Host 'If the enemy is not killed or any trace is missing, the final result will be INCONCLUSIVE.'
    }
    $connectionStarted = $null
    $connectingSlots = @{}
    $startupDeadline = [DateTime]::UtcNow.AddSeconds(300)
    while ([DateTime]::UtcNow -lt $startupDeadline -and $connectingSlots.Count -lt $PlayerCount) {
        foreach ($client in $clients) {
            if ($client.HasExited) { throw "A player client exited during startup (process $($client.Id)). Check each Player-N\logs folder." }
        }
        for ($slot = 1; $slot -le $PlayerCount; $slot++) {
            if ($connectingSlots.ContainsKey($slot)) { continue }
            $playerLogDirectory = Join-Path $playerProfilesRoot "Player-$slot\logs"
            $playerLog = Get-ChildItem -LiteralPath $playerLogDirectory -File -Filter 'session-*.log' -ErrorAction SilentlyContinue |
                Where-Object { $_.LastWriteTime -ge $launchTimes[$slot].AddSeconds(-2) } |
                Sort-Object LastWriteTime -Descending | Select-Object -First 1
            if ($null -eq $playerLog) { continue }
            $logText = Get-Content -LiteralPath $playerLog.FullName -Raw -ErrorAction SilentlyContinue
            if ($logText -match '\[coop\] connecting player') {
                $connectingSlots[$slot] = $true
                if ($null -eq $connectionStarted) { $connectionStarted = [DateTime]::UtcNow }
                Write-Host "Player $slot reached the relay. ($($connectingSlots.Count)/$PlayerCount clients started their join)"
            }
        }
        if ($null -ne $connectionStarted -and [DateTime]::UtcNow -gt $connectionStarted.AddSeconds(170)) {
            throw "Not all $PlayerCount clients reached the relay before the 180-second join timeout. Check each Player-N\logs folder."
        }
        Start-Sleep -Milliseconds 500
    }
    if ($connectingSlots.Count -lt $PlayerCount) { throw 'A client did not finish game boot within five minutes. Check each Player-N\logs folder.' }

    $admitted = $false
    $admissionDeadline = [DateTime]::UtcNow.AddSeconds(10)
    while ([DateTime]::UtcNow -lt $admissionDeadline) {
        $serverText = if (Test-Path -LiteralPath $serverLog) { Get-Content -LiteralPath $serverLog -Raw } else { '' }
        if (([regex]::Matches($serverText, 'admitted immediately')).Count -ge $PlayerCount) { $admitted = $true; break }
        if ($serverText -match 'Rejected a client:') { throw "The relay rejected a client. See $serverLog" }
        Start-Sleep -Milliseconds 250
    }
    if (-not $admitted) { throw "$PlayerCount join attempt(s) began but the relay did not admit them. See $serverLog and each Player-N\logs folder." }

    $launchComplete = $true
    if ($DurationSeconds -gt 0) {
        Write-Host "Running the admitted local session for $DurationSeconds second(s)."
        $durationDeadline = [DateTime]::UtcNow.AddSeconds($DurationSeconds)
        $remoteBoatSteerSent = $false
        while ([DateTime]::UtcNow -lt $durationDeadline) {
            foreach ($client in $clients) {
                if ($client.HasExited) {
                    $launchComplete = $false
                    throw "Player client process $($client.Id) exited before the requested test duration (exit code $($client.ExitCode)). Check its Player-N\logs folder."
                }
            }
            foreach ($shardProcess in $simulators) {
                if ($shardProcess.HasExited) {
                    $launchComplete = $false
                    throw "Headless simulator process $($shardProcess.Id) exited before the requested test duration (exit code $($shardProcess.ExitCode)). Check its Simulator-N\logs folder."
                }
            }
            if ($TestRemoteBoatBoarding -and -not $remoteBoatSteerSent) {
                $playerOneLog = Join-Path $sessionDirectory 'Simulator\stderr.log'
                if (Test-Path -LiteralPath $playerOneLog -PathType Leaf) {
                    $logText = Get-Content -LiteralPath $playerOneLog -Raw
                    $nativeBoarded = $logText -match '\[coop-boat-board-result\] player=1 boatOwner=2 .*native=ride-init-succeeded promoted=1\b'
                    if ($nativeBoarded) {
                        # Inputs are tied to play-scene retraces and cannot be
                        # injected live by this harness. Let the built-in
                        # post-board throttle window run to its scheduled point.
                        $remoteBoatSteerSent = $true
                    }
                }
            }
            Start-Sleep -Seconds 1
        }
        foreach ($client in $clients) {
            if (-not $client.HasExited) { $null = $client.CloseMainWindow() }
        }
        $closeDeadline = [DateTime]::UtcNow.AddSeconds(20)
        while ([DateTime]::UtcNow -lt $closeDeadline -and
               @($clients | Where-Object { -not $_.HasExited }).Count -gt 0) {
            Start-Sleep -Milliseconds 250
        }
        foreach ($client in $clients) {
            if (-not $client.HasExited) {
                Stop-Process -Id $client.Id -Force -ErrorAction SilentlyContinue
            }
        }
    }
    Write-Host ''
    if ($SimulatorCount -eq 0) {
        Write-Host "All $PlayerCount rendered client(s) are admitted to the relay. Close the game window(s) to stop this test."
    } else {
        Write-Host "The headless simulator and all $PlayerCount client(s) are admitted. Close the game window(s) to stop this test."
    }
    while (@($clients | Where-Object { -not $_.HasExited }).Count -gt 0) {
        $exitedSimulator = @($simulators | Where-Object { $_.HasExited } | Select-Object -First 1)
        if ($exitedSimulator.Count -gt 0) {
            $launchComplete = $false
            throw 'A headless simulator shard exited during the test. Check the Simulator-N logs.'
        }
        Start-Sleep -Seconds 1
    }
}
finally {
    foreach ($client in $clients) {
        if (-not $launchComplete -and -not $client.HasExited) {
            Stop-Process -Id $client.Id -Force -ErrorAction SilentlyContinue
        }
    }
    # Stop producers before waiting for their redirected output pipes to reach
    # EOF. Otherwise the simulator's CopyToAsync task remains open forever.
    foreach ($shardProcess in $simulators) {
        if (-not $shardProcess.HasExited) {
            Stop-Process -Id $shardProcess.Id -Force -ErrorAction SilentlyContinue
        }
    }
    if ($null -ne $server -and -not $server.HasExited) {
        Stop-Process -Id $server.Id -Force -ErrorAction SilentlyContinue
    }
    for ($outputIndex = 0; $outputIndex -lt $clientOutputTasks.Count; $outputIndex++) {
        try { $null = $clientOutputTasks[$outputIndex].GetAwaiter().GetResult() }
        catch { Write-Warning "Could not finish draining a player log: $_" }
        finally { $clientOutputStreams[$outputIndex].Dispose() }
    }
    foreach ($client in $clients) { $client.Dispose() }
    foreach ($shardProcess in $simulators) {
        $shardProcess.Dispose()
    }
    if ($null -ne $server) {
        $server.Dispose()
    }
    Remove-Item Env:\BLUEWAKE_COOP_SERVER_LOG -ErrorAction SilentlyContinue
    Remove-Item Env:\BLUEWAKE_COOP_STATE_FILE -ErrorAction SilentlyContinue
    Remove-Item Env:\BLUEWAKE_COOP_SERVER_TRACE_LIFECYCLE -ErrorAction SilentlyContinue
    Remove-Item Env:\BLUEWAKE_COOP_SERVER_TRACE_ITEM_CARRY -ErrorAction SilentlyContinue
    # Startup stdout contains the short-lived session token; do not leave it in the log folder.
    Remove-Item -LiteralPath $stdoutPath -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $stderrPath -Force -ErrorAction SilentlyContinue
}

Write-Host "Relay diagnostics saved to: $serverLog"
if ($TestRemoteBoatBoarding) {
    # Boarding is native on each rendered client. Each boat owner's simulator
    # separately proves that the relay rider claim drives native boat physics.
    $playerOneSimulatorLog = Join-Path $sessionDirectory 'Simulator\stderr.log'
    $playerOneClientLogDirectory = Join-Path $sessionDirectory 'players\Player-1\logs'
    $playerTwoBoatSimulatorLog = Join-Path $sessionDirectory 'Simulator-1\stderr.log'
    $evidencePath = Join-Path $sessionDirectory 'remote-boat-boarding-evidence.txt'
    $missingEvidence = [System.Collections.Generic.List[string]]::new()
    $evidenceLines = [System.Collections.Generic.List[string]]::new()

    $playerOneSimulatorLines = [System.Collections.Generic.List[string]]::new()
    if (Test-Path -LiteralPath $playerOneSimulatorLog -PathType Leaf) {
        foreach ($line in Get-Content -LiteralPath $playerOneSimulatorLog) {
            $playerOneSimulatorLines.Add($line)
        }
    } else {
        $missingEvidence.Add("Player 1 simulator diagnostics missing: $playerOneSimulatorLog")
    }
    $playerTwoClientDiagnosticsPath = Join-Path $playerProfilesRoot 'Player-2\stderr.log'
    $playerTwoClientDiagnostics = if (Test-Path -LiteralPath $playerTwoClientDiagnosticsPath -PathType Leaf) {
        @(Get-Content -LiteralPath $playerTwoClientDiagnosticsPath)
    } else {
        $missingEvidence.Add("Player 2 rendered-client diagnostics missing: $playerTwoClientDiagnosticsPath")
        @()
    }
    $playerOneClientLogs = if (Test-Path -LiteralPath $playerOneClientLogDirectory -PathType Container) {
        @(Get-ChildItem -LiteralPath $playerOneClientLogDirectory -Filter 'session-*.log' -File |
            Where-Object { $_.LastWriteTime -ge $launchTimes[1].AddSeconds(-2) })
    } else { @() }
    if ($playerOneClientLogs.Count -eq 0) {
        $missingEvidence.Add("Player 1 client session diagnostics missing: $playerOneClientLogDirectory")
    }
    $playerOneClientLines = [System.Collections.Generic.List[string]]::new()
    $playerOneClientLineSet = [System.Collections.Generic.HashSet[string]]::new(
        [System.StringComparer]::Ordinal)
    foreach ($clientLog in $playerOneClientLogs) {
        foreach ($line in Get-Content -LiteralPath $clientLog.FullName) {
            $normalizedLine = $line -replace '^\d{2}:\d{2}:\d{2}\.\d{3} ', ''
            if ($playerOneClientLineSet.Add($normalizedLine)) {
                $playerOneClientLines.Add($normalizedLine)
            }
        }
    }
    $playerOneClientDiagnosticsPath = Join-Path $playerProfilesRoot 'Player-1\stderr.log'
    $playerOneClientDiagnostics = if (Test-Path -LiteralPath $playerOneClientDiagnosticsPath -PathType Leaf) {
        @(Get-Content -LiteralPath $playerOneClientDiagnosticsPath)
    } else {
        $missingEvidence.Add("Player 1 rendered-client diagnostics missing: $playerOneClientDiagnosticsPath")
        @()
    }
    # Native draw/collision diagnostics may be emitted only on stderr. Merge
    # both streams before evaluating visibility and preserve one copy when a
    # runtime build mirrors stderr records into its timestamped session log.
    foreach ($line in $playerOneClientDiagnostics) {
        $normalizedLine = $line -replace '^\d{2}:\d{2}:\d{2}\.\d{3} ', ''
        if ($playerOneClientLineSet.Add($normalizedLine)) {
            $playerOneClientLines.Add($normalizedLine)
        }
    }
    $relayBoatBindingLines = if (Test-Path -LiteralPath $serverLog -PathType Leaf) {
        @(Get-Content -LiteralPath $serverLog | Where-Object {
            $_ -match '^\[coop-boat-binding\].*\brider=1 owner=2\b' -or
            $_ -match '^\[coop-boat-binding\] owner=2 driver=1\b' -or
            $_ -match '^\[coop-boat-binding\].*\brider=2 owner=1\b' -or
            $_ -match '^\[coop-boat-binding\] owner=1 driver=2\b'
        })
    } else {
        @()
    }
    $renderedClientBoardingLines = @($playerOneClientDiagnostics | Where-Object {
        $_ -match '^\[coop-boat-board-result\] player=1\b'
    })
    $renderedClientSuccessfulBoardingLines = @($renderedClientBoardingLines | Where-Object {
        $_ -match '\bboatOwner=2\b.*\bnative=ride-init-succeeded\b.*\bpromoted=1\b'
    })
    $playerTwoRenderedBoardingLines = @($playerTwoClientDiagnostics | Where-Object {
        $_ -match '^\[coop-boat-board-result\] player=2\b'
    })
    $playerTwoRenderedSuccessfulBoardingLines = @($playerTwoRenderedBoardingLines | Where-Object {
        $_ -match '\bboatOwner=1\b.*\bnative=ride-init-succeeded\b.*\bpromoted=1\b'
    })
    $ownerSimulatorLines = if (Test-Path -LiteralPath $playerTwoBoatSimulatorLog -PathType Leaf) {
        @(Get-Content -LiteralPath $playerTwoBoatSimulatorLog)
    } else {
        $missingEvidence.Add("Player 2 boat-owner simulator diagnostics missing: $playerTwoBoatSimulatorLog")
        @()
    }

    $assignedRiderLines = @($ownerSimulatorLines | Where-Object {
        $_ -match '^\[coop-boat-input\] applied rider input to boat CPAD\s+boatOwner=2 driver=1\b'
    })
    $playerOneAssignedRiderLines = @($playerOneSimulatorLines | Where-Object {
        $_ -match '^\[coop-boat-input\] applied rider input to boat CPAD\s+boatOwner=1 driver=2\b'
    })
    $playerOneNativeBoatControlLines = @($playerOneSimulatorLines | Where-Object {
        $_ -match '^\[coop-boat-control-scope\].*\bowner=1 driver=2\b.*\beventMode=0\b.*\bmStick=0x(?!00000000)[0-9A-Fa-f]{8}\b.*\bfwdVel=0x(?!00000000)[0-9A-Fa-f]{8}\b'
    })
    $playerTwoNativeBoatControlLines = @($ownerSimulatorLines | Where-Object {
        $_ -match '^\[coop-boat-control-scope\].*\bowner=2 driver=1\b.*\beventMode=0\b.*\bmStick=0x(?!00000000)[0-9A-Fa-f]{8}\b.*\bfwdVel=0x(?!00000000)[0-9A-Fa-f]{8}\b'
    })
    $playerOneRiderBindingLines = @($relayBoatBindingLines | Where-Object {
        $_ -match '^\[coop-boat-binding\].*\brider=2 owner=1\b' -or
        $_ -match '^\[coop-boat-binding\] owner=1 driver=2\b'
    })
    $playerTwoRiderBindingLines = @($relayBoatBindingLines | Where-Object {
        $_ -match '^\[coop-boat-binding\].*\brider=1 owner=2\b' -or
        $_ -match '^\[coop-boat-binding\] owner=2 driver=1\b'
    })
    $playerOneOwnedPaddleLines = @($playerOneSimulatorLines | Where-Object {
        $_ -match '^\[coop-sim-ship-input\] (before|after)\b.*\bslot=1\b.*\bshipMode=2\b'
    })
    $playerOneBoatPositionLines = [System.Collections.Generic.List[string]]::new()
    $playerTwoBoatPositionLines = [System.Collections.Generic.List[string]]::new()
    $playerOneInputLineIndex = -1
    for ($lineIndex = 0; $lineIndex -lt $playerOneSimulatorLines.Count; $lineIndex++) {
        if ($playerOneSimulatorLines[$lineIndex] -match '^\[coop-boat-input\] applied rider input to boat CPAD\s+boatOwner=1 driver=2\b') {
            $playerOneInputLineIndex = $lineIndex
            break
        }
    }
    $playerTwoInputLineIndex = -1
    for ($lineIndex = 0; $lineIndex -lt $ownerSimulatorLines.Count; $lineIndex++) {
        if ($ownerSimulatorLines[$lineIndex] -match '^\[coop-boat-input\] applied rider input to boat CPAD\s+boatOwner=2 driver=1\b') {
            $playerTwoInputLineIndex = $lineIndex
            break
        }
    }
    for ($lineIndex = $playerOneInputLineIndex + 1;
         $lineIndex -ge 0 -and $lineIndex -lt $playerOneSimulatorLines.Count;
         $lineIndex++) {
        if ($playerOneSimulatorLines[$lineIndex] -match '^\[coop-boat-state\].*\bmode=2\b.*\bpos=[0-9A-Fa-f]+,[0-9A-Fa-f]+,[0-9A-Fa-f]+\b') {
            $playerOneBoatPositionLines.Add($playerOneSimulatorLines[$lineIndex])
        }
    }
    for ($lineIndex = $playerTwoInputLineIndex + 1;
         $lineIndex -ge 0 -and $lineIndex -lt $ownerSimulatorLines.Count;
         $lineIndex++) {
        if ($ownerSimulatorLines[$lineIndex] -match '^\[coop-boat-state\].*\bmode=2\b.*\bpos=[0-9A-Fa-f]+,[0-9A-Fa-f]+,[0-9A-Fa-f]+\b') {
            $playerTwoBoatPositionLines.Add($ownerSimulatorLines[$lineIndex])
        }
    }
    $playerOneBoatPositionTuples = @($playerOneBoatPositionLines | ForEach-Object {
        [regex]::Match($_, '\bpos=([0-9A-Fa-f]+),[0-9A-Fa-f]+,([0-9A-Fa-f]+)') | ForEach-Object {
            if ($_.Success) { "$($_.Groups[1].Value),$($_.Groups[2].Value)" }
        }
    } | Select-Object -Unique)
    $playerTwoBoatPositionTuples = @($playerTwoBoatPositionLines | ForEach-Object {
        [regex]::Match($_, '\bpos=([0-9A-Fa-f]+),[0-9A-Fa-f]+,([0-9A-Fa-f]+)') | ForEach-Object {
            if ($_.Success) { "$($_.Groups[1].Value),$($_.Groups[2].Value)" }
        }
    } | Select-Object -Unique)
    $ownerPaddleModeLines = @($ownerSimulatorLines | Where-Object {
        # The mode hook can report either side of procWait's transition.
        # In the remote-boarding run, the verified native paddle initializer
        # changes mCurMode during that call, so the first observation is an
        # "after" sample (shipMode=2), followed by a retail TALK event.
        $_ -match '^\[coop-sim-ship-input\] (before|after)\b.*\bslot=2\b.*\bshipMode=2\b'
    })
    $playerOneRemoteBoatVisuals = Get-PlayerOneRemoteBoatVisualEvidence -Lines $playerOneClientLines.ToArray()
    $ownerTwoPoseLines = $playerOneRemoteBoatVisuals.OwnerTwoPoseLines
    $ownerTwoPoseTuples = $playerOneRemoteBoatVisuals.OwnerTwoPoseTuples
    if ($renderedClientSuccessfulBoardingLines.Count -eq 0) {
        $missingEvidence.Add('Player 1 rendered client did not prove its own native boarding success on the Player 2 boat (native=ride-init-succeeded, promoted=1). Authority-simulator boarding is not a substitute.')
    }
    if (($relayBoatBindingLines -join "`n") -notmatch '\[coop-boat-binding\].*\brider=1 owner=2\b' -or
        ($relayBoatBindingLines -join "`n") -notmatch '\[coop-boat-binding\] owner=2 driver=1\b') {
        $missingEvidence.Add('The relay did not record both Player 1 -> Player 2 boat binding and Player 1 as the Player 2 boat driver.')
    }
    if ($playerTwoRenderedSuccessfulBoardingLines.Count -eq 0) {
        $missingEvidence.Add('Player 2 rendered client did not prove native boarding success on Player 1 boat (native=ride-init-succeeded, promoted=1).')
    }
    if (($playerOneRiderBindingLines -join "`n") -notmatch '\[coop-boat-binding\].*\brider=2 owner=1\b' -or
        ($playerOneRiderBindingLines -join "`n") -notmatch '\[coop-boat-binding\] owner=1 driver=2\b') {
        $missingEvidence.Add('The relay did not record Player 2 -> Player 1 boat binding and Player 2 as the Player 1 boat driver.')
    }
    if ($assignedRiderLines.Count -eq 0) {
        $missingEvidence.Add('The Player 2 boat simulator did not log server-assigned Player 1 input (boatOwner=2, driver=1).')
    }
    if ($playerOneAssignedRiderLines.Count -eq 0) {
        $missingEvidence.Add('The Player 1 boat simulator did not log server-assigned Player 2 input (boatOwner=1, driver=2).')
    }
    if ($playerOneNativeBoatControlLines.Count -eq 0) {
        $missingEvidence.Add('Player 1 boat owner did not show native nonzero stick and forward velocity while Player 2 steered it with the event gate released.')
    }
    if ($playerTwoNativeBoatControlLines.Count -eq 0) {
        $missingEvidence.Add('Player 2 boat owner did not show native nonzero stick and forward velocity while Player 1 steered it with the event gate released.')
    }
    if ($ownerPaddleModeLines.Count -eq 0) {
        $missingEvidence.Add('The Player 2 owner simulator did not show the native ship reaching PADDLE_MOVE mode (shipMode=2) for the assigned rider.')
    }
    if ($playerOneOwnedPaddleLines.Count -eq 0) {
        $missingEvidence.Add('The Player 1 owner simulator did not show its native ship reaching PADDLE_MOVE mode (shipMode=2) for the assigned rider.')
    }
    if ($playerOneBoatPositionTuples.Count -lt 2) {
        $missingEvidence.Add('The Player 1 owner simulator did not record two distinct paddle-mode boat positions after Player 2 input was applied.')
    }
    if ($playerTwoBoatPositionTuples.Count -lt 2) {
        $missingEvidence.Add('The Player 2 owner simulator did not record two distinct paddle-mode boat positions after Player 1 input was applied.')
    }
    if (-not $playerOneRemoteBoatVisuals.HasRemoteCollisionRegistration) {
        $missingEvidence.Add('Player 1 rendered client did not register collision for a remote owner=2 Red Lions actor.')
    }
    if (-not $playerOneRemoteBoatVisuals.HasRemoteBoatNativeDraw) {
        $missingEvidence.Add('Player 1 rendered client did not submit a native body-and-head draw for the registered remote owner=2 Red Lions actor.')
    }
    if (-not $playerOneRemoteBoatVisuals.HasDistinctOwnerTwoHorizontalPoses) {
        $missingEvidence.Add('Player 1 rendered client did not observe at least two distinct horizontal authoritative owner=2 Red Lions poses.')
    }

    $evidenceLines.Add('Remote Red Lions visibility, native client boarding, and owner simulation evidence')
    $evidenceLines.Add("Player 1 rendered client log(s): $($playerOneClientLogs.FullName -join ', ')")
    $evidenceLines.Add("Player 1 rendered-client stderr: $playerOneClientDiagnosticsPath")
    $evidenceLines.Add("Player 1 authority simulator log: $playerOneSimulatorLog")
    $evidenceLines.Add("Player 2 owner-simulator log: $playerTwoBoatSimulatorLog")
    $evidenceLines.Add("Player 2 rendered-client diagnostics: $playerTwoClientDiagnosticsPath")
    $evidenceLines.Add("Shared Player 1 client/authority anchor: $($testPlayerPositionsBySlot[1])")
    $evidenceLines.Add('--- Rendered Player 1 client: remote boat native visibility proof (not boarding proof) ---')
    $evidenceLines.Add('Remote owner=2 collision registrations:')
    foreach ($line in $playerOneRemoteBoatVisuals.RemoteCollisionLines) { $evidenceLines.Add($line) }
    $evidenceLines.Add('Remote owner=2 boat body-and-head native draw submissions:')
    foreach ($line in $playerOneRemoteBoatVisuals.RemoteBoatDrawLines) { $evidenceLines.Add($line) }
    $evidenceLines.Add('Rendered-client authoritative owner=2 horizontal pose updates:')
    foreach ($line in $ownerTwoPoseLines) { $evidenceLines.Add($line) }
    $evidenceLines.Add('Distinct rendered-client owner=2 horizontal poses:')
    foreach ($pose in $ownerTwoPoseTuples) { $evidenceLines.Add($pose) }
    $evidenceLines.Add('--- Rendered Player 1 client: its own native checkJumpRideShip result ---')
    foreach ($line in $renderedClientBoardingLines) { $evidenceLines.Add($line) }
    $evidenceLines.Add('--- Rendered Player 2 client: its own native checkJumpRideShip result ---')
    foreach ($line in $playerTwoRenderedBoardingLines) { $evidenceLines.Add($line) }
    $evidenceLines.Add('--- Relay: server-recorded rider-to-boat and driver binding ---')
    foreach ($line in $relayBoatBindingLines) { $evidenceLines.Add($line) }
    $evidenceLines.Add('--- Owner simulators: assigned rider control and native boat movement ---')
    $evidenceLines.Add('--- Assigned rider input on Player 2 boat ---')
    foreach ($line in $assignedRiderLines) { $evidenceLines.Add($line) }
    $evidenceLines.Add('--- Assigned rider input on Player 1 boat ---')
    foreach ($line in $playerOneAssignedRiderLines) { $evidenceLines.Add($line) }
    $evidenceLines.Add('--- Native Player 1 boat controls while Player 2 steers ---')
    foreach ($line in $playerOneNativeBoatControlLines) { $evidenceLines.Add($line) }
    $evidenceLines.Add('--- Native Player 2 boat controls while Player 1 steers ---')
    foreach ($line in $playerTwoNativeBoatControlLines) { $evidenceLines.Add($line) }
    $evidenceLines.Add('--- Player 1 owner-side paddle-mode boat positions after Player 2 input ---')
    foreach ($line in $playerOneBoatPositionLines) { $evidenceLines.Add($line) }
    foreach ($position in $playerOneBoatPositionTuples) { $evidenceLines.Add($position) }
    $evidenceLines.Add('--- Player 2 owner-side paddle-mode boat positions after Player 1 input ---')
    foreach ($line in $playerTwoBoatPositionLines) { $evidenceLines.Add($line) }
    foreach ($position in $playerTwoBoatPositionTuples) { $evidenceLines.Add($position) }
    $evidenceLines.Add('--- Owner-side native paddle-mode state ---')
    foreach ($line in $ownerPaddleModeLines) { $evidenceLines.Add($line) }
    $evidenceLines.Add('Each client proves its own native boarding; the owner simulators are checked for rider assignment, native boat control, and changing boat positions.')
    if ($missingEvidence.Count -gt 0) {
        $evidenceLines.Add('--- INCONCLUSIVE: required proof missing ---')
        foreach ($item in $missingEvidence) { $evidenceLines.Add($item) }
    } else {
        $evidenceLines.Add('PASS: both rendered clients boarded the other player boat, the relay recorded both rider/boat assignments, and both owner simulators showed native stick, forward velocity, and changing boat positions; Player 1 remote visibility was checked separately.')
    }
    [System.IO.File]::WriteAllLines(
        $evidencePath, $evidenceLines.ToArray(),
        [System.Text.UTF8Encoding]::new($false))

    Write-Host "Remote-boat evidence saved to: $evidencePath"
    if ($missingEvidence.Count -gt 0) {
        Write-Warning 'Remote-boat boarding result is INCONCLUSIVE; no successful shared-boat boarding is claimed.'
        foreach ($item in $missingEvidence) { Write-Warning "  $item" }
        throw "Remote boat boarding is INCONCLUSIVE. Review $evidencePath and the referenced session logs."
    }
    Write-Host 'Verified: both rendered clients boarded the other player boat, both relay assignments were recorded, and both owner simulators showed native boat movement. Player 1 remote rendered visibility was verified separately.'
}
if ($VerifyMovement) {
    if (-not (Test-Path -LiteralPath $serverLog -PathType Leaf)) {
        throw "Movement verification could not find relay diagnostics: $serverLog"
    }
    $relayLines = @(Get-Content -LiteralPath $serverLog)
    $relayDiagnostics = $relayLines -join "`n"
    $movementExpectations = @(
        @{ Slot = 1; Stick = '0,54' },
        @{ Slot = 2; Stick = '54,0' },
        @{ Slot = 3; Stick = '0,-54' },
        @{ Slot = 4; Stick = '-54,0' }
    )
    foreach ($movement in $movementExpectations) {
        if ($movement.Slot -gt $PlayerCount) { continue }
        $clientLog = Join-Path $playerProfilesRoot "Player-$($movement.Slot)\stderr.log"
        if (-not (Test-Path -LiteralPath $clientLog -PathType Leaf) -or
            (Get-Content -LiteralPath $clientLog -Raw) -notmatch
                "\[coop-actor\] spawn gate local=$($movement.Slot)\b.*\bgameplay=1\b.*\bgate_ready=1\b") {
            throw "Movement verification failed: Player $($movement.Slot) never reached its active gameplay control gate. Inspect $clientLog"
        }
        $pattern = "Player $($movement.Slot) input changed at snapshot .*stick=$($movement.Stick)"
        if ($relayDiagnostics -notmatch $pattern) {
            throw "Movement verification failed: relay did not record Player $($movement.Slot)'s distinct stick input. Inspect $serverLog"
        }
        $expectedInputLine = -1
        $positionBefore = $null
        $expectedInputPattern = "^Player $($movement.Slot) input changed at snapshot \d+: .*\bstick=$([regex]::Escape($movement.Stick))\b.*\bpos=([0-9A-Fa-f]{8},[0-9A-Fa-f]{8},[0-9A-Fa-f]{8})"
        for ($lineIndex = 0; $lineIndex -lt $relayLines.Count; $lineIndex++) {
            if ($relayLines[$lineIndex] -match $expectedInputPattern) {
                $expectedInputLine = $lineIndex
                $positionBefore = $Matches[1]
                break
            }
        }
        if ($expectedInputLine -lt 0) {
            throw "Movement verification failed: could not parse Player $($movement.Slot)'s input position. Inspect $serverLog"
        }
        $positionAfter = $null
        $neutralInputPattern = "^Player $($movement.Slot) input changed at snapshot \d+: .*\bstick=0,0\b.*\bpos=([0-9A-Fa-f]{8},[0-9A-Fa-f]{8},[0-9A-Fa-f]{8})"
        for ($lineIndex = $expectedInputLine + 1; $lineIndex -lt $relayLines.Count; $lineIndex++) {
            if ($relayLines[$lineIndex] -match $neutralInputPattern) {
                $positionAfter = $Matches[1]
                break
            }
        }
        if ([string]::IsNullOrWhiteSpace($positionAfter) -or
            $positionAfter -eq $positionBefore) {
            throw "Movement verification failed: Player $($movement.Slot)'s position did not change during its scripted movement. Inspect $serverLog"
        }
        $latestSnapshot = $null
        $snapshotPattern = "^Player $($movement.Slot): \d+ independent snapshots; stage=(?<stage>\S+) room=(?<room>\d+) active=(?<active>[01])"
        foreach ($line in $relayLines) {
            if ($line -match $snapshotPattern) { $latestSnapshot = $line }
        }
        if ([string]::IsNullOrWhiteSpace($latestSnapshot) -or
            $latestSnapshot -notmatch $snapshotPattern -or
            $Matches['active'] -ne '1') {
            throw "Movement verification failed: Player $($movement.Slot) was not active in its latest relay gameplay snapshot. Inspect $serverLog"
        }
        foreach ($remoteSlot in 1..$PlayerCount) {
            if ($remoteSlot -eq $movement.Slot) { continue }
            $remoteActorPattern = "\[coop-actor\] phase-2 entry .*\bmatched=$remoteSlot\b.*\bid=0x(?!00000000)[0-9A-Fa-f]{8}"
            if ((Get-Content -LiteralPath $clientLog -Raw) -notmatch
                $remoteActorPattern) {
                throw "Movement verification failed: Player $($movement.Slot) did not register remote Link $remoteSlot. Inspect $clientLog"
            }
        }
    }
    Write-Host "Verified: all $PlayerCount player slots reached gameplay and remained active in the latest relay snapshot, the relay received each distinct scripted stick direction, and every client registered the other remote Link actor(s)."
}
if ($TestSharedChest) {
    $sharedChestRoles = @(
        @{ Name = 'Player 1'; Path = (Join-Path $playerProfilesRoot 'Player-1\stderr.log') },
        @{ Name = 'Player 2'; Path = (Join-Path $playerProfilesRoot 'Player-2\stderr.log') },
        @{ Name = 'headless simulator'; Path = (Join-Path $sessionDirectory 'Simulator\stderr.log') }
    )
    foreach ($role in $sharedChestRoles) {
        if (-not (Test-Path -LiteralPath $role.Path -PathType Leaf)) {
            throw "Shared-chest verification could not find $($role.Name) diagnostics: $($role.Path)"
        }
        $roleLog = Get-Content -LiteralPath $role.Path -Raw
        if ($roleLog -notmatch '\[coop-tbox\] applied shared open state and collision') {
            throw "Shared chest did not reconcile on $($role.Name). Inspect $($role.Path) and $serverLog"
        }
    }
    Write-Host 'Verified: the already-loaded chest reached the shared open/collision state on Player 1, Player 2, and the headless simulator.'
    Write-Host 'This check does not verify physical chest interaction or treasure-event/reward ownership.'
}
if ($TestSharedDoor) {
    $playerOneLog = Join-Path $playerProfilesRoot 'Player-1\stderr.log'
    $playerTwoLog = Join-Path $playerProfilesRoot 'Player-2\stderr.log'
    foreach ($path in @($playerOneLog, $playerTwoLog, $serverLog)) {
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
            throw "Shared-door verification could not find diagnostics: $path"
        }
    }
    $playerOneText = Get-Content -LiteralPath $playerOneLog -Raw
    $playerTwoText = Get-Content -LiteralPath $playerTwoLog -Raw
    $serverText = Get-Content -LiteralPath $serverLog -Raw
    $room10DoorObjectId = '3688469514679792836'
    if ($serverText -notmatch "Player [12] changed world object $room10DoorObjectId to revision 1\.") {
        throw "The relay did not commit M_NewD2 room-10 door object $room10DoorObjectId at revision 1. Inspect $serverLog"
    }
    if ($playerOneText -notmatch '\[coop-door-test\] seeded M_NewD2 boss key and injected room-10 memory switch 0x40') {
        throw "Player 1 did not inject the test switch into its disposable runtime save. Inspect $playerOneLog"
    }
    if ($playerOneText -notmatch '\[coop-door-test\] shared M_NewD2 room-10 switch 0x40 is active locally') {
        throw "Player 1 did not apply the shared door switch. Inspect $playerOneLog and $serverLog"
    }
    if ($playerTwoText -notmatch '\[coop-door-test\] shared M_NewD2 room-10 switch 0x40 is active locally') {
        throw "Player 2 did not apply the shared door switch. Inspect $playerTwoLog and $serverLog"
    }
    if ($playerTwoText -match '\[coop-door-test\] seeded M_NewD2 boss key and injected room-10 memory switch 0x40') {
        throw "Player 2 also injected the test switch, so its local state cannot prove relay propagation. Inspect $playerTwoLog"
    }
    if ($serverText -notmatch 'Player [12] admitted immediately') {
        throw "The relay did not admit the two clients required for the shared-progress check. Inspect $serverLog"
    }
    Write-Host 'Verified the relay committed the M_NewD2 room-10 door object and Player 2 received the switch; local switch traces alone do not pass this check.'
    Write-Host 'This does not verify physical door interaction, key spending, or the keyed-door race in gameplay.'
}
if ($TestSharedKeyDoor) {
    $playerOneLog = Join-Path $playerProfilesRoot 'Player-1\stderr.log'
    $remotePlayerLogs = @(2..$PlayerCount | ForEach-Object {
        Join-Path $playerProfilesRoot "Player-$_\stderr.log"
    })
    foreach ($path in @($playerOneLog) + $remotePlayerLogs + @($serverLog)) {
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
            throw "Shared keyed-door verification could not find diagnostics: $path"
        }
    }
    $playerOneText = Get-Content -LiteralPath $playerOneLog -Raw
    $remotePlayerTexts = @($remotePlayerLogs | ForEach-Object {
        Get-Content -LiteralPath $_ -Raw
    })
    $serverText = Get-Content -LiteralPath $serverLog -Raw
    if ($playerOneText -notmatch '\[coop-door-test\] seeded one M_NewD2 small key after shared progress apply for physical room-0 Door10; switch remains closed') {
        throw "Player 1 did not seed the test key while leaving the door switch closed. Inspect $playerOneLog"
    }
    $doorUnlock = [regex]::Match($playerOneText,
        '\[coop-world\] door unlock submitted(?: from pending ordered interaction)? stage=M_NewD2 room=0 actor=([0-9A-Fa-f]{16}) key-stage=3 local-spend=1\b')
    if (-not $doorUnlock.Success) {
        throw "Player 1 did not physically unlock the room-0 keyed door and submit a one-key spend. Inspect $playerOneLog and $serverLog"
    }
    $doorObjectId = ([Convert]::ToUInt64($doorUnlock.Groups[1].Value, 16)).ToString()
    if ($serverText -notmatch "Player 1 changed world object $doorObjectId to revision 1\.") {
        throw "The relay did not commit Player 1's physical keyed-door event for object $doorObjectId. Inspect $serverLog"
    }
    for ($slot = 2; $slot -le $PlayerCount; $slot++) {
        if ($remotePlayerTexts[$slot - 2] -notmatch '\[coop-door-test\] shared M_NewD2 room-0 switch 0x3C is active locally') {
            throw "Player $slot did not apply the physically opened door switch. Inspect $($remotePlayerLogs[$slot - 2]) and $serverLog"
        }
    }
    Write-Host "Verified the retail room-0 Door10 interaction consumed one small key and its switch synchronized through the relay to Players 2-$PlayerCount."
}
if ($VerifyCarry) {
    $playerOneLog = Join-Path $playerProfilesRoot 'Player-1\stderr.log'
    $playerTwoLog = Join-Path $playerProfilesRoot 'Player-2\stderr.log'
    foreach ($path in @($playerOneLog, $playerTwoLog)) {
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
            throw "Carry verification could not find diagnostics: $path"
        }
    }
    $playerOneText = Get-Content -LiteralPath $playerOneLog -Raw
    $playerTwoText = Get-Content -LiteralPath $playerTwoLog -Raw
    $heldActorIds = @([regex]::Matches($playerOneText,
        '\[coop-carry-snapshot\] side=player .*id=([0-9A-Fa-f]{16}) profile=01CC carrier=1 prop=1 valid=1') |
        ForEach-Object { $_.Groups[1].Value.ToUpperInvariant() } |
        Select-Object -Unique)
    if ($heldActorIds.Count -lt 1) {
        throw "No real DRC stone grab was captured. Inspect $playerOneLog"
    }
    $heldSnapshot = [regex]::Match($playerOneText,
        '\[coop-carry-snapshot\] side=player actor=0x[0-9A-Fa-f]+ process=0x[0-9A-Fa-f]+ id=([0-9A-Fa-f]{16}) profile=01CC carrier=1 prop=1 valid=1')
    if (-not $heldSnapshot.Success) {
        throw "Player 1 never published the grabbed stone as a carried prop. Inspect $playerOneLog"
    }
    $actorId = $heldSnapshot.Groups[1].Value
    if ($playerTwoText -notmatch "\[coop-carry-trace\] remote-state-received local-player=2 carrier=1 profile=0x01CC actor=0x[0-9A-Fa-f]+ process=0x[0-9A-Fa-f]+ actor-id=$actorId\b") {
        throw "Player 2 did not receive the same carried stone identity $actorId. Inspect $playerTwoLog"
    }
    if ($playerTwoText -notmatch "\[coop-carry-draw\] DRCSTONE-dispatch player=2 .*actor-id=$actorId authoritative=1 snapshot-carrier=1 carrier=1 .*model-valid=1 event0310=1") {
        throw "Player 2 did not reach the valid remote stone draw path for $actorId. Inspect $playerTwoLog"
    }
    if ($playerOneText -notmatch "\[coop-carry-trace\] released-snapshot .*id=$actorId active=1 valid=1 relevant=1 .*carrier=0 prop=0") {
        throw "Player 1 did not publish the same stone released from carry. Inspect $playerOneLog"
    }
    if ($playerTwoText -notmatch "\[coop-carry-trace\] remote-state-released local-player=2 previous-carrier=1 profile=0x01CC actor=0x[0-9A-Fa-f]+ process=0x[0-9A-Fa-f]+ actor-id=$actorId\b") {
        throw "Player 2 did not observe the same stone's release. Inspect $playerTwoLog"
    }
    $looseMotionCount = [regex]::Matches($playerTwoText,
        "\[coop-carry-trace\] remote-loose-motion local-player=2 profile=0x01CC actor-id=$actorId\b").Count
    $acceptedTerminalDelete = $playerTwoText -match
        "\[coop-carry-trace\] tombstone-delete-attempt actor-id=$actorId profile=0x01CC revision=\d+"
    if ($looseMotionCount -lt 1 -or
        ($looseMotionCount -lt 3 -and -not $acceptedTerminalDelete)) {
        throw "Player 2 observed $looseMotionCount post-release motion updates for $actorId and no accepted terminal deletion. Inspect $playerTwoLog"
    }
    Write-Host "Verified one real DRC stone pickup/throw: both clients traced actor $actorId, Player 2 reached its valid draw path, and the released prop either continued moving or reached its accepted terminal deletion."
    Write-Host 'This log-based check does not prove pixel visibility or rule out every camera glitch.'
}
if ($TestConfirmedDeletion) {
    $simulatorLog = Join-Path $sessionDirectory 'Simulator\stderr.log'
    $remoteClientLog = Join-Path $playerProfilesRoot 'Player-2\stderr.log'
    $evidenceParser = Join-Path $PSScriptRoot 'VERIFY_CONFIRMED_DELETION.py'
    Write-Host ''
    Write-Host 'Checking confirmed-deletion evidence for the same enemy across simulator and Player 2...'
    & py -3 $evidenceParser --simulator-log $simulatorLog --remote-client-log $remoteClientLog
    if ($LASTEXITCODE -eq 0) {
        Write-Host 'Confirmed actor-deletion smoke passed for this local session.'
    } else {
        Write-Warning 'Confirmed actor-deletion smoke is INCONCLUSIVE; no successful multiplayer deletion is claimed.'
        Write-Host "Keep the logs for review: $simulatorLog ; $remoteClientLog"
    }
}
