# Builds the DeckOS GoldBerg test game into a game folder (default: build\goldberg-testgame\DeckOS Test Game):
#   DeckTestGame.exe, the stand-in steam_api64.dll and steam_appid.txt (480, Steam's sample game Spacewar).
# Usage: tools\goldberg-testgame\build.ps1 [-Out <folder>]
param([string]$Out)
. "$PSScriptRoot\..\env.ps1"
$ErrorActionPreference = 'Stop'
if (-not $Out) { $Out = Join-Path $BuildDir 'goldberg-testgame\DeckOS Test Game' }
New-Item -ItemType Directory -Force $Out | Out-Null
$env:PATH = "$MingwDir\bin;$env:PATH"
$gcc = Join-Path $MingwDir 'bin\gcc.exe'
& $gcc -O2 -s -o (Join-Path $Out 'DeckTestGame.exe') "$PSScriptRoot\testgame.c"
if ($LASTEXITCODE -ne 0) { throw 'the game did not build' }
& $gcc -O2 -s -shared -o (Join-Path $Out 'steam_api64.dll') "$PSScriptRoot\standin_steam_api.c"
if ($LASTEXITCODE -ne 0) { throw 'the stand-in dll did not build' }
[IO.File]::WriteAllText((Join-Path $Out 'steam_appid.txt'), '480')
Write-Output "[testgame] $Out"
