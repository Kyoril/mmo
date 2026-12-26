# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
#
# Brings up an isolated E2E test stack (login + realm + world server) on dedicated ports
# with throwaway databases, ready for e2e_client scenario runs.
#
# Usage:
#   powershell -File tools/e2e/e2e_up.ps1 [-BuildConfig Debug|RelWithDebInfo|Release] [-HostedMaps "0,1"] [-Shards [-AllDirect | -OneNode]] [-Proxied] [-Workers]
#
# Requirements:
#   - Servers built with -DMMO_WITH_DEV_COMMANDS=ON (GM cheat commands)
#   - mysql.exe on PATH, MMO_E2E_MYSQL_PASSWORD env var set (user via MMO_E2E_MYSQL_USER, default root)

[CmdletBinding()]
param(
	[ValidateSet("Debug", "RelWithDebInfo", "Release")]
	[string]$BuildConfig = "Debug",
	# Map 0 is the open-world dev map; map 1 is the crypt dungeon (Sevrin Wax
	# encounter); map 2 is the Collision playground with the traversal test field
	# (updrafts for the glide scenarios). All are hosted by default so the full
	# scenario suite can exercise them without every caller having to know that.
	[string]$HostedMaps = "0,1,2",
	# Two world nodes and tiny shards: the second player on a map opens a second shard, and four
	# players fill the world. For scenarios with the header "-- e2e-stack: shards".
	[switch]$Shards,
	# Players reach the world node through the realm instead of connecting to it. For scenarios with the
	# header "-- e2e-stack: proxied".
	[switch]$Proxied,
	# With -Shards: players connect to both nodes themselves, and a shard takes five players. For
	# scenarios with the header "-- e2e-stack: direct".
	[switch]$AllDirect,
	# With -Shards: one node runs all shards. For scenarios with the header "-- e2e-stack: onenode".
	[switch]$OneNode,
	# With -Shards: up to three players per shard, so that one shard can take the players of the other when
	# it closes. For scenarios with the header "-- e2e-stack: merging" and
	# with only the first node reachable for "mixedmerging".
	[switch]$Merging,
	# With -Shards: two nodes, but one shard per map. For scenarios with the header "-- e2e-stack: retiring".
	[switch]$SingleShard,
	# The realm is a hub and two workers, with any kind of world nodes. For scenarios with the header
	# "-- e2e-stack: workers", which have the world nodes of "direct".
	[switch]$Workers
)

$ErrorActionPreference = "Stop"
Import-Module (Join-Path $PSScriptRoot "e2e_common.psm1") -Force

$s = Get-E2eSettings
$binDir = Join-Path (Join-Path $s.RepoRoot "bin") $BuildConfig
$runtime = $s.RuntimeDir
$configDir = Join-Path $runtime "config"
$logDir = Join-Path $runtime "logs"
$pidFile = Join-Path $runtime "pids.json"

# If a previous stack is still running, tear it down first (idempotent bring-up).
if (Test-Path $pidFile)
{
	Write-Host "Previous e2e stack detected - tearing it down first..."
	& (Join-Path $PSScriptRoot "e2e_down.ps1")
}

# Fail fast on missing prerequisites before touching anything.
Get-MysqlExe | Out-Null
Get-MysqlCredentials | Out-Null
foreach ($target in @("login_server", "realm_server", "world_server"))
{
	if (-not (Test-Path (Join-Path $binDir (Get-ExeName $target))))
	{
		throw "$(Get-ExeName $target) not found in $binDir. Build it first: cmake --build build -t $target --config $BuildConfig"
	}
}

New-Item -ItemType Directory -Force $configDir, $logDir | Out-Null

#############################################################################################
# 1. Throwaway databases: drop, create, seed baselines. Servers self-migrate on startup
#    from data/{login,realm}/updates (updatePath in the generated configs below).
#############################################################################################

Write-Host "Resetting e2e databases ($($s.LoginDb), $($s.RealmDb))..."
Invoke-Mysql -Sql "DROP DATABASE IF EXISTS ``$($s.LoginDb)``; CREATE DATABASE ``$($s.LoginDb)``; DROP DATABASE IF EXISTS ``$($s.RealmDb)``; CREATE DATABASE ``$($s.RealmDb)``;" | Out-Null
Invoke-MysqlScriptFile -Path (Join-Path $s.RepoRoot "data/login/login_db_schema_full.sql") -Database $s.LoginDb -StripUse
Invoke-MysqlScriptFile -Path (Join-Path $s.RepoRoot "data/realm/realm_db_schema_full.sql") -Database $s.RealmDb -StripUse

#############################################################################################
# 2. Generate server configs. Registration hashes are sha1(UPPERNAME:UPPERPASSWORD) and can
#    be computed upfront because this script chooses the credentials.
#############################################################################################

$mysqlCred = Get-MysqlCredentials
$dataDir = (Join-Path $s.RepoRoot "data/editor/data") -replace '\\', '/'
$navDir = (Join-Path $s.RepoRoot "data/editor/nav") -replace '\\', '/'
$worldDataDir = (Join-Path $s.RepoRoot "data/client") -replace '\\', '/'
$scriptsDir = (Join-Path $s.RepoRoot "data/scripts") -replace '\\', '/'
# The test world node "uploads" bug reports into this folder (file:// bug API) instead of the
# real bug API; scenarios read them back through MMO_E2E_BUG_DIR (set by e2e_run.ps1).
$bugReportDir = (Join-Path $s.RuntimeDir "bugs") -replace '\\', '/'
if (Test-Path $bugReportDir) { Remove-Item -Recurse -Force $bugReportDir }
New-Item -ItemType Directory -Force -Path $bugReportDir | Out-Null
# Crash reports of earlier runs are "uploaded" here instead of to the live crash API.
$crashReportDir = (Join-Path $s.RuntimeDir "crashes") -replace '\\', '/'
$loginUpdates = (Join-Path $s.RepoRoot "data/login/updates") -replace '\\', '/'
$realmUpdates = (Join-Path $s.RepoRoot "data/realm/updates") -replace '\\', '/'

$realmHash = Get-Sha1Hex "$($s.RealmName):$($s.RealmPassword)"

$worldNodes = @(@{ Key = "world"; Name = $s.WorldName; Password = $s.WorldPassword; WebPort = $s.WorldWebPort; WebSslPort = $s.WorldWebSslPort; PlayerPort = $s.WorldPlayerPort; IsDirect = -not $Proxied })
$shardCfg = ""
if ($Shards)
{
	# Players connect to the first node themselves and reach the second one through the realm.
	if (-not $OneNode)
	{
		$worldNodes += @{ Key = "world2"; Name = $s.World2Name; Password = $s.World2Password; WebPort = $s.World2WebPort; WebSslPort = $s.World2WebSslPort; PlayerPort = $s.World2PlayerPort; IsDirect = [bool]$AllDirect }
	}
	$shardCfg = @"

shards =
(
	maxPerMap = $(if ($SingleShard) { 1 } else { 2 })
	softLimit = $(if ($Merging) { 3 } else { 1 })
	hardLimit = $(if ($AllDirect -or $OneNode -or $Merging) { 5 } else { 2 })
	autoMerge = 0
	closeCountdownSeconds = 15
	moveRetrySeconds = 6
)
"@
}

# Loopback only: a server that listens on all interfaces makes Windows Firewall ask for every new worktree.
$versionAndBind = @"
version = 1
bindAddress = "127.0.0.1"
"@

$loginCfg = @"
$versionAndBind

mysqlDatabase =
(
	port = 3306
	host = "127.0.0.1"
	user = "$($mysqlCred.User)"
	password = "$($mysqlCred.Password)"
	database = "$($s.LoginDb)"
	updatePath = "$loginUpdates"
	poolSize = 4
)

webServer =
(
	port = $($s.LoginWebPort)
	ssl_port = $($s.LoginWebSslPort)
	user = "$($s.WebUser)"
	password = "$($s.WebPassword)"
)

playerManager =
(
	port = $($s.LoginPlayerPort)
	maxCount = 100
)

realmManager =
(
	port = $($s.LoginRealmPort)
	maxCount = 16
)

log =
(
	active = 1
	fileName = "logs/login"
	buffering = 0
)

crashReport =
(
	enabled = 1
	apiUrl = "file://$crashReportDir"
)
"@

# One process has all roles, unless there are workers. Players are never sent to the hub, so it needs no port for them.
$realmProcesses = @(@{ Key = "realm"; PlayerPort = $s.RealmPlayerPort; LinkPort = $s.RealmWorldPort; Cluster = "" })
if ($Workers)
{
	$realmProcesses[0].Cluster = "cluster =`n(`n`trole = `"hub`"`n)"
	foreach ($number in 1, 2)
	{
		$playerPort = $s["Worker${number}PlayerPort"]
		$realmProcesses += @{
			Key = "worker$number"; Name = "WORKER$number"; Password = "E2EWORKERPASS"; PlayerPort = $playerPort; LinkPort = $s["Worker${number}LinkPort"]
			Cluster = @"
cluster =
(
	role = "worker"
	hubAddress = "127.0.0.1"
	hubPort = $($s.RealmWorldPort)
	name = "WORKER$number"
	passwordHash = "$(Get-Sha1Hex "WORKER${number}:E2EWORKERPASS")"
	clientAddress = "127.0.0.1"
	clientPort = $playerPort
	internalAddress = "127.0.0.1"
)
"@
		}
	}
}

foreach ($process in $realmProcesses)
{
$realmCfg = @"
$versionAndBind

mysqlDatabase =
(
	port = 3306
	host = "127.0.0.1"
	user = "$($mysqlCred.User)"
	password = "$($mysqlCred.Password)"
	database = "$($s.RealmDb)"
	updatePath = "$realmUpdates"
	poolSize = 4
)

realmConfig =
(
	loginServerAddress = "127.0.0.1"
	loginServerPort = $($s.LoginRealmPort)
	realmName = "$($s.RealmName)"
	realmPasswordHash = "$realmHash"
)

webServer =
(
	port = $($s.RealmWebPort)
	ssl_port = $($s.RealmWebSslPort)
	user = "$($s.WebUser)"
	password = "$($s.WebPassword)"
)

playerManager =
(
	port = $($process.PlayerPort)
	maxCount = 20
)

worldManager =
(
	port = $($process.LinkPort)
	maxCount = 16
)
$shardCfg
$($process.Cluster)

folders =
(
	data = "$dataDir"
)

log =
(
	active = 1
	fileName = "logs/$($process.Key)"
	buffering = 0
)

crashReport =
(
	enabled = 1
	apiUrl = "file://$crashReportDir"
)
"@
Set-Content -Path (Join-Path $configDir "$($process.Key)_server.cfg") -Value $realmCfg -Encoding UTF8
}

# Note: the world server does not use its database yet (program.cpp DB setup is TODO);
# the section is kept for forward compatibility but no mmo_world_e2e database is created.
foreach ($node in $worldNodes)
{
$worldCfg = @"
$versionAndBind

mysqlDatabase =
(
	port = 3306
	host = "127.0.0.1"
	user = "$($mysqlCred.User)"
	password = "$($mysqlCred.Password)"
	database = "mmo_world_e2e"
)

worldConfig =
(
	realmServerAddress = "127.0.0.1"
	realmServerPort = $($s.RealmWorldPort)
	realmServerAuthName = "$($node.Name)"
	realmServerPassword = "$(Get-Sha1Hex "$($node.Name):$($node.Password)")"
	hostedMaps = {$HostedMaps}
)

webServer =
(
	port = $($node.WebPort)
	ssl_port = $($node.WebSslPort)
	user = "$($s.WebUser)"
	password = "$($s.WebPassword)"
)

playerManager =
(
	maxCount = 100
	characterSaveSeconds = 10
)

playerServer =
(
	port = $($node.PlayerPort)
	publicAddress = "$(if ($node.IsDirect) { "127.0.0.1" })"
)

folders =
(
	data = "$dataDir"
	maps = "$navDir"
	worldData = "$worldDataDir"
	scripts = "$scriptsDir"
)

bugReport =
(
	enabled = 1
	apiUrl = "file://$bugReportDir"
	apiKey = ""
)

log =
(
	active = 1
	fileName = "logs/world"
	buffering = 0
)

crashReport =
(
	enabled = 1
	apiUrl = "file://$crashReportDir"
)
"@
Set-Content -Path (Join-Path $configDir "$($node.Key)_server.cfg") -Value $worldCfg -Encoding UTF8
}

Set-Content -Path (Join-Path $configDir "login_server.cfg") -Value $loginCfg -Encoding UTF8

#############################################################################################
# 3. Launch and register, strictly sequenced with readiness checks.
#############################################################################################

$pids = [ordered]@{}

# The pid file is rewritten after each server start so that e2e_down.ps1 can clean up
# even if a later bring-up step fails.
function Save-Pids
{
	$pids | ConvertTo-Json | Set-Content -Path $pidFile -Encoding UTF8
}

Write-Host "Starting login server..."
$loginOut = Join-Path $logDir "login_server.out.log"
$login = Start-E2eServer -ExePath (Join-Path $binDir (Get-ExeName "login_server")) `
	-Arguments @("-c", (Join-Path $configDir "login_server.cfg")) `
	-WorkingDirectory (Join-Path $runtime "login") -StdoutPath $loginOut
$pids.login = $login.Id
Save-Pids
Wait-HttpReady -Url "http://127.0.0.1:$($s.LoginWebPort)/uptime" -User $s.WebUser -Password $s.WebPassword `
	-TimeoutSec 30 -Description "login server REST"

Write-Host "Registering realm, test account and GM level at login server..."
$loginRest = "http://127.0.0.1:$($s.LoginWebPort)"
Invoke-RestForm -Url "$loginRest/create-realm" -User $s.WebUser -Password $s.WebPassword `
	-Form @{ id = $s.RealmName; password = $s.RealmPassword; address = "127.0.0.1"; port = $s.RealmPlayerPort } | Out-Null
Invoke-RestForm -Url "$loginRest/create-account" -User $s.WebUser -Password $s.WebPassword `
	-Form @{ id = $s.AccountName; password = $s.AccountPassword } | Out-Null
Invoke-RestForm -Url "$loginRest/gm-level" -User $s.WebUser -Password $s.WebPassword `
	-Form @{ account_name = $s.AccountName; gm_level = 3 } | Out-Null

Write-Host "Starting realm server..."
$realmOut = Join-Path $logDir "realm_server.out.log"
$realm = Start-E2eServer -ExePath (Join-Path $binDir (Get-ExeName "realm_server")) `
	-Arguments @("-c", (Join-Path $configDir "realm_server.cfg")) `
	-WorkingDirectory (Join-Path $runtime "realm") -StdoutPath $realmOut
$pids.realm = $realm.Id
Save-Pids
Wait-HttpReady -Url "http://127.0.0.1:$($s.RealmWebPort)/uptime" -User $s.WebUser -Password $s.WebPassword `
	-TimeoutSec 30 -Description "realm server REST"
Wait-RealmOnline -LoginRestUrl $loginRest -User $s.WebUser -Password $s.WebPassword `
	-RealmName $s.RealmName -TimeoutSec 30

if ($Workers)
{
	Write-Host "Starting realm workers..."
	$realmRest = "http://127.0.0.1:$($s.RealmWebPort)"
	foreach ($process in $realmProcesses | Where-Object { $_.Key -ne "realm" })
	{
		Invoke-RestForm -Url "$realmRest/create-worker" -User $s.WebUser -Password $s.WebPassword `
			-Form @{ id = $process.Name; password = $process.Password } | Out-Null
		$worker = Start-E2eServer -ExePath (Join-Path $binDir (Get-ExeName "realm_server")) `
			-Arguments @("-c", (Join-Path $configDir "$($process.Key)_server.cfg")) `
			-WorkingDirectory (Join-Path $runtime $process.Key) -StdoutPath (Join-Path $logDir "$($process.Key)_server.out.log")
		$pids[$process.Key] = $worker.Id
		Save-Pids
	}
	# For scenarios that kill the hub and start it again, see e2e/shared/kill_node.lua.
	Set-Content -Path (Join-Path $runtime "restart_hub.ps1") -Encoding UTF8 -Value @"
Import-Module "$PSScriptRoot/e2e_common.psm1" -DisableNameChecking
`$hub = Start-E2eServer -ExePath "$(Join-Path $binDir (Get-ExeName "realm_server"))" -Arguments @("-c", "$(Join-Path $configDir "realm_server.cfg")") ``
	-WorkingDirectory "$(Join-Path $runtime "realm")" -StdoutPath "$(Join-Path $logDir "realm_server_restarted.out.log")"
`$pids = Get-Content "$pidFile" -Raw | ConvertFrom-Json
`$pids.realm = `$hub.Id
`$pids | ConvertTo-Json | Set-Content -Path "$pidFile" -Encoding UTF8
"@
	Wait-RealmWorkers -RealmRestUrl $realmRest -User $s.WebUser -Password $s.WebPassword -Count 2 -TimeoutSec 60
}

Write-Host "Registering world nodes at realm server..."
foreach ($node in $worldNodes)
{
Invoke-RestForm -Url "http://127.0.0.1:$($s.RealmWebPort)/create-world" -User $s.WebUser -Password $s.WebPassword `
	-Form @{ id = $node.Name; password = $node.Password } | Out-Null
}

Write-Host "Starting world server..."
$worldStarted = (Get-Date).AddSeconds(-1)
foreach ($node in $worldNodes)
{
	$world = Start-E2eServer -ExePath (Join-Path $binDir (Get-ExeName "world_server")) `
		-Arguments @("-c", (Join-Path $configDir "$($node.Key)_server.cfg")) `
		-WorkingDirectory (Join-Path $runtime $node.Key) -StdoutPath (Join-Path $logDir "$($node.Key)_server.out.log")
	$pids[$node.Key] = $world.Id
	Save-Pids
}
# The world server has no REST service yet; its file log (flushed per line) is the only
# reliable readiness signal.
foreach ($node in $worldNodes)
{
	Wait-LogContains -PathGlob (Join-Path $runtime "$($node.Key)/logs/*.log") -Pattern "Successfully authenticated at the realm server" `
		-TimeoutSec 60 -Description "world-to-realm authentication" -NewerThan $worldStarted
}

#############################################################################################
# 4. Persist stack state for the e2e_client.
#############################################################################################

# Connection info consumed by e2e_client --config (phase 2+ of the harness).
[ordered]@{
	loginHost       = "127.0.0.1"
	loginPort       = $s.LoginPlayerPort
	realmName       = $s.RealmName
	accountName     = $s.AccountName
	accountPassword = $s.AccountPassword
	characterName   = "Smoke"  # letters only, 3-12 chars (realm-side validation)
	createCharacter = $true
	race            = 0
	class           = 0        # Mage - has mana, so scenarios can cast spells
	gender          = 0
} | ConvertTo-Json | Set-Content -Path (Join-Path $runtime "e2e_client.json") -Encoding UTF8

Write-Host ""
Write-Host "E2E stack is up:"
Write-Host "  login  : pid $($pids.login)  (auth $($s.LoginPlayerPort), REST $($s.LoginWebPort))"
Write-Host "  realm  : pid $($pids.realm)  (game $($s.RealmPlayerPort), REST $($s.RealmWebPort))"
foreach ($process in $realmProcesses | Where-Object { $_.Key -ne "realm" }) { Write-Host "  worker : pid $($pids[$process.Key])  (game $($process.PlayerPort))" }
foreach ($node in $worldNodes) { Write-Host "  world  : pid $($pids[$node.Key]) ($($node.Name))" }
Write-Host "  account: $($s.AccountName) (GM 3)"
Write-Host "  logs   : $logDir"
Write-Host "Tear down with: powershell -File tools/e2e/e2e_down.ps1"
