@echo off
rem BlueWake coop profile-all launcher (2026-12-02). Drop this file into
rem the extracted BlueWake/ co-op package folder next to PLAYER1.bat.
rem Pass the player slot as the first argument: PLAYER_PROFILE_ALL.bat 1
rem Enables every opt-in client profiler so one run yields the three
rem per-second lines needed to localise two-client FPS cost.
setlocal
if "%~1"=="" (
    echo Usage: PLAYER_PROFILE_ALL.bat ^<slot 1..4^>
    exit /b 2
)
set BLUEWAKE_COOP_PROFILE_TICK=1
set BLUEWAKE_COOP_PROFILE_EXCHANGE=1
set BLUEWAKE_COOP_PROFILE_ACTOR_INDEX=1
rem The shipped co-op package names its per-slot launchers PLAYER1.bat,
rem PLAYER2.bat, ... Call the one matching the slot argument.
if not exist "%~dp0PLAYER%~1.bat" (
    echo PLAYER%~1.bat not found next to this script. Drop this launcher
    echo into the extracted BlueWake/ folder that contains PLAYER1.bat.
    exit /b 3
)
call "%~dp0PLAYER%~1.bat"
endlocal
