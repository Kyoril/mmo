# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
#
# Measures how much one realm server carries: starts a login and a realm server of their own, fills their throwaway databases
# with accounts and characters, and lets realm_load play the world nodes and the clients. See README.md.
#
# Usage:
#   powershell -File tools/realm_load/run.ps1 -Clients 1000 [-Nodes 4] [-Seconds 60] [-Workers 2 | -PlayedWorkers 20 | -PasswordLogins 170] [-BufferedLog] [-ToolArguments "..."]
#
# Exit code: 0 if the run counts, 2 if realm or tool did not keep up, 1 for everything else.

[CmdletBinding()]
param(
	[int]$Clients = 1000,
	[int]$Nodes = 4,
	[int]$Seconds = 60,
	# More than 0: the realm is a hub and this many workers, and the clients spread over them.
	[int]$Workers = 0,
	# More than 0: the realm is only a hub, and realm_load plays this many workers and all nodes. No client is connected to anything.
	[int]$PlayedWorkers = 0,
	# With -PlayedWorkers: on how many maps the players are, what share of them is in a guild, and how many friends everybody has.
	[int]$Maps = 2,
	[int]$GuildPercent = 50,
	[int]$GuildSize = 100,
	[ValidateRange(0, 10)]
	[int]$Friends = 10,
	[int]$LoginsPerSecond = 50,
	# More than 0: measures only the login server, with that many logins with a password per second, spread over -Clients accounts.
	[int]$PasswordLogins = 0,
	# Connections to the database per process, for login and realm server.
	[int]$PoolSize = 4,
	# Another MySQL server than the installed one: the one mysql_instance.ps1 has started on this port.
	[int]$MysqlPort = 0,
	# With -Workers: kills the last worker that many seconds into the measurement, see docs/realm-load.md. The run does not count then
	# (exit code 2), because the clients of that worker stay outside.
	[int]$KillWorkerAfter = 0,
	# With -Workers or -PlayedWorkers: kills the hub that many seconds into the measurement. Nobody can whisper or change the map from then on, so this run
	# does not count either.
	[int]$KillHubAfter = 0,
	# With -KillHubAfter: starts another hub at once, which takes everything over. Such a run may count.
	[switch]$RestartHub,
	# Shards a map may have. A shard attracts players up to 150 and takes 200 at most, so this belongs well above Clients / 150.
	# 0: 64, or more if there are more than 6,400 clients.
	[int]$ShardsPerMap = 0,
	[ValidateSet("Debug", "RelWithDebInfo", "Release")]
	[string]$BuildConfig = "Release",
	# Servers write their log line by line in production. This buffers it, to see what that costs.
	[switch]$BufferedLog,
	# Name of the result files, by default made of the number of clients.
	[string]$Name = "",
	# Leaves servers and databases as they are afterwards, for a profiler or a look into the database.
	[switch]$KeepStack,
	# Another realm server than the one just built, to compare two builds.
	[string]$RealmExe = "",
	# Passed on to realm_load, for example "--whisper-seconds 10 --map-change-seconds 60".
	[string]$ToolArguments = ""
)

$ErrorActionPreference = "Stop"
Import-Module (Join-Path $PSScriptRoot "../e2e/e2e_common.psm1") -Force

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path
$binDir = Join-Path $repoRoot "bin/$BuildConfig"
$runtime = Join-Path $repoRoot "artifacts/realm-load"
if ($Workers -and $PlayedWorkers) { throw "Either -Workers or -PlayedWorkers" }
if (-not $ShardsPerMap) { $ShardsPerMap = [math]::Max(64, [math]::Ceiling($Clients / 100)) }
if (-not $Name -and $PasswordLogins) { $Name = "logins-$PasswordLogins" }
if (-not $Name) { $Name = "$Clients$(if ($Workers) { "-$($Workers)workers" })$(if ($PlayedWorkers) { "-$($PlayedWorkers)played" })$(if ($BufferedLog) { '-buffered' })" }

# Away from the ports of the development stack and of all E2E stacks.
$loginPlayerPort = 23724
$loginRealmPort = 26279
$loginWebPort = 28090
$realmPlayerPort = 28129
$realmWorldPort = 26280
$realmWebPort = 28092
# The first worker has these ports, the next ones follow.
$workerPlayerPort = 28150
$workerLinkPort = 26290
$workerPassword = "LOADWORKERPASS"

$loginDb = "mmo_login_load"
$realmDb = "mmo_realm_load"
$webUser = "mmo-load"
$webPassword = "load-secret"
$realmName = "LOADREALM"
$realmPassword = "LOADREALMPASS"

$hubCluster = "cluster =`n(`n`trole = `"hub`"`n)"

# The defaults of LoadProfile, and guild_rank_permissions::All.
$groupedPercent = 60
$groupSize = 5
$guildPermissions = 511

# Has to match src/realm_load/load_identity.h.
$sessionKey = "4C4F4144" * 10
$nodePassword = "LOADNODEPASS"

$loginExe = Join-Path $binDir (Get-ExeName "login_server")
$realmExe = if ($RealmExe) { (Resolve-Path $RealmExe).Path } else { Join-Path $binDir (Get-ExeName "realm_server") }
$toolExe = Join-Path $binDir (Get-ExeName "realm_load")
foreach ($exe in @($loginExe, $realmExe, $toolExe))
{
	if (-not (Test-Path $exe)) { throw "$exe is missing. Build it first: cmake --build build --config $BuildConfig -t login_server realm_server realm_load" }
}

New-Item -ItemType Directory -Force $runtime | Out-Null
$dataDir = (Join-Path $repoRoot "data/editor/data") -replace '\\', '/'
$logBuffering = [int][bool]$BufferedLog
if ($MysqlPort)
{
	# Only for this process. The password belongs to the throwaway instance.
	$env:MMO_E2E_MYSQL_PORT = $MysqlPort
	$env:MMO_E2E_MYSQL_USER = "root"
	$env:MMO_E2E_MYSQL_PASSWORD = "load-secret"
}
$cred = Get-MysqlCredentials
$started = @()

function Get-DatabaseConfig([string]$Database, [string]$Updates)
{
	return @"
mysqlDatabase =
(
	port = $(if ($MysqlPort) { $MysqlPort } else { 3306 })
	host = "127.0.0.1"
	user = "$($cred.User)"
	password = "$($cred.Password)"
	database = "$Database"
	updatePath = "$((Join-Path $repoRoot $Updates) -replace '\\', '/')"
	poolSize = $PoolSize
)
"@
}

function Get-CommonConfig([string]$Log, [int]$WebPort)
{
	return @"
webServer =
(
	port = $WebPort
	ssl_port = $($WebPort + 1)
	user = "$webUser"
	password = "$webPassword"
)

log =
(
	active = 1
	fileName = "logs/$Log"
	buffering = $logBuffering
)

crashReport =
(
	enabled = 0
	apiUrl = ""
)
"@
}

# Copies the rows of the template character to all others, in every table that belongs to a character.
function Get-CloneStatements([int]$Template)
{
	$columns = Invoke-Mysql -Sql @"
SELECT c.TABLE_NAME, c.COLUMN_NAME, c.EXTRA FROM information_schema.COLUMNS c
WHERE c.TABLE_SCHEMA = '$realmDb' AND c.TABLE_NAME LIKE 'character\_%' ORDER BY c.TABLE_NAME, c.ORDINAL_POSITION;
"@ | Select-Object -Skip 1 | ForEach-Object { $f = "$_" -split "`t"; [pscustomobject]@{ Table = $f[0]; Column = $f[1]; Extra = $f[2] } }

	foreach ($table in ($columns | Group-Object Table))
	{
		$owner = $table.Group | Where-Object { $_.Column -in @("character", "character_id", "owner", "guid") } | Select-Object -First 1
		if (-not $owner) { continue }

		$copied = @($table.Group | Where-Object { $_.Extra -notmatch "auto_increment" })
		$names = ($copied | ForEach-Object { "``$($_.Column)``" }) -join ", "
		$values = ($copied | ForEach-Object { if ($_.Column -eq $owner.Column) { "c.id" } else { "t.``$($_.Column)``" } }) -join ", "
		"INSERT INTO ``$realmDb``.``$($table.Name)`` ($names) SELECT $values FROM ``$realmDb``.``$($table.Name)`` t JOIN ``$realmDb``.``characters`` c ON c.id > $Template WHERE t.``$($owner.Column)`` = $Template;"
	}
}

function Invoke-Tool([string[]]$Arguments, [string]$Log)
{
	$process = Start-Process -FilePath $toolExe -ArgumentList $Arguments -WorkingDirectory $runtime -PassThru -WindowStyle Hidden `
		-RedirectStandardOutput $Log -RedirectStandardError "$Log.err"
	# Without this the exit code is lost when the process ends.
	$null = $process.Handle
	return $process
}

function Get-Usage([System.Diagnostics.Process]$Process)
{
	$Process.Refresh()
	$threads = @{}
	foreach ($thread in $Process.Threads)
	{
		try { $threads[$thread.Id] = $thread.TotalProcessorTime.TotalSeconds } catch {}
	}
	return @{ Time = Get-Date; Total = $Process.TotalProcessorTime.TotalSeconds; Threads = $threads; Memory = $Process.WorkingSet64 }
}

# Writes the settings of a process of the realm.
function Set-RealmConfig([string]$Key, [int]$PlayerPort, [int]$LinkPort, [string]$Cluster)
{
	Set-Content (Join-Path $runtime "$Key.cfg") -Encoding UTF8 -Value @"
version = 1
bindAddress = "127.0.0.1"

$(Get-DatabaseConfig $realmDb "data/realm/updates")

$(Get-CommonConfig $Key $realmWebPort)

realmConfig =
(
	loginServerAddress = "127.0.0.1"
	loginServerPort = $loginRealmPort
	realmName = "$realmName"
	realmPasswordHash = "$(Get-Sha1Hex "${realmName}:${realmPassword}")"
)

playerManager =
(
	port = $PlayerPort
	maxCount = $($Clients * 2 + 10)
)

worldManager =
(
	port = $LinkPort
	maxCount = 255
)

$Cluster

shards =
(
	maxPerMap = $ShardsPerMap
)

folders =
(
	data = "$dataDir"
)
"@
}

# Starts the process that has the REST interface: the whole realm or its hub.
function Start-Realm
{
	$process = Start-E2eServer -ExePath $realmExe -Arguments @("-c", "`"$runtime/realm.cfg`"") -WorkingDirectory (Join-Path $runtime "realm") -StdoutPath (Join-Path $runtime "realm.out.log")
	Wait-HttpReady -Url "http://127.0.0.1:$realmWebPort/uptime" -User $webUser -Password $webPassword -TimeoutSec 120 -Description "realm server" | Out-Null
	Wait-RealmOnline -LoginRestUrl "http://127.0.0.1:$loginWebPort" -User $webUser -Password $webPassword -RealmName $realmName -TimeoutSec 30 | Out-Null
	return $process
}

# Calculates the processor time a process of the realm used, in percent of one core.
function Get-UsageReport($Before, $After)
{
	$span = ($After.Time - $Before.Time).TotalSeconds
	$threads = @($After.Threads.Keys | Where-Object { $Before.Threads.ContainsKey($_) } | ForEach-Object { ($After.Threads[$_] - $Before.Threads[$_]) / $span * 100 } | Sort-Object -Descending)
	return [ordered]@{
		realmCpuPercentOfOneCore     = [math]::Round(($After.Total - $Before.Total) / $span * 100, 1)
		realmBusiestThreadPercent    = [math]::Round($threads[0], 1)
		realmOtherThreadsPercent     = @($threads | Select-Object -Skip 1 -First 5 | ForEach-Object { [math]::Round($_, 1) })
		realmMemoryMB                = [math]::Round($After.Memory / 1MB)
	}
}

# Measures the login server alone: everybody comes with a password and leaves with the list of realms.
# Returns the exit code of the tool.
function Measure-Logins([System.Diagnostics.Process]$Login)
{
	Write-Host "Creating $Clients accounts..."
	for ($i = 1; $i -le $Clients; $i++)
	{
		Invoke-RestForm -Url "http://127.0.0.1:$loginWebPort/create-account" -User $webUser -Password $webPassword -Form @{ id = "LOAD{0:D5}" -f $i; password = "LOADPASSWORD" } | Out-Null
	}

	Write-Host "Logging in $PasswordLogins times per second for $Seconds seconds..."
	$report = Join-Path $runtime "$Name.json"
	$toolLog = Join-Path $runtime "$Name.log"
	Remove-Item $report -ErrorAction SilentlyContinue
	$tool = Invoke-Tool @("--password-logins", $PasswordLogins, "--clients", $Clients, "--seconds", $Seconds, "--login", "127.0.0.1:$loginPlayerPort", "--report", "`"$report`"") $toolLog
	$usage = [ordered]@{}
	while (-not $tool.HasExited)
	{
		Start-Sleep -Milliseconds 100
		if ($Login.HasExited) { throw "The login server has ended on its own" }
		if (-not $before -and (Select-String -Path $toolLog -Pattern "^MEASURING" -Quiet))
		{
			$before = Get-Usage $Login
			$toolBefore = Get-Usage $tool
		}
		if ($before -and -not $usage.Count -and (Select-String -Path $toolLog -Pattern "^MEASURED" -Quiet))
		{
			$used = Get-UsageReport $before (Get-Usage $Login)
			$toolAfter = Get-Usage $tool
			$usage.loginCpuPercentOfOneCore = $used.realmCpuPercentOfOneCore
			$usage.loginBusiestThreadPercent = $used.realmBusiestThreadPercent
			$usage.loginOtherThreadsPercent = $used.realmOtherThreadsPercent
			$usage.loginMemoryMB = $used.realmMemoryMB
			$usage.toolCpuPercentOfOneCore = [math]::Round(($toolAfter.Total - $toolBefore.Total) / ($toolAfter.Time - $toolBefore.Time).TotalSeconds * 100, 1)
		}
	}
	$tool.WaitForExit()

	$usage | ConvertTo-Json | Set-Content (Join-Path $runtime "$Name-usage.json") -Encoding UTF8
	$usage | Format-Table -HideTableHeaders | Out-String | Write-Host
	Get-Content $report -ErrorAction SilentlyContinue | Write-Host
	if ($tool.ExitCode -eq 0 -and (-not $usage.Count -or $usage.toolCpuPercentOfOneCore -ge 80))
	{
		Write-Host "The tool was at its own limit or the processor time was not read, so the run does not count"
		return 2
	}
	return $tool.ExitCode
}

$exitCode = 1
try
{
	Write-Host "Resetting $loginDb and $realmDb..."
	Invoke-Mysql -Sql "DROP DATABASE IF EXISTS ``$loginDb``; CREATE DATABASE ``$loginDb``; DROP DATABASE IF EXISTS ``$realmDb``; CREATE DATABASE ``$realmDb``;" | Out-Null
	Invoke-MysqlScriptFile -Path (Join-Path $repoRoot "data/login/login_db_schema_full.sql") -Database $loginDb -StripUse
	Invoke-MysqlScriptFile -Path (Join-Path $repoRoot "data/realm/realm_db_schema_full.sql") -Database $realmDb -StripUse

	Set-Content (Join-Path $runtime "login.cfg") -Encoding UTF8 -Value @"
version = 1
bindAddress = "127.0.0.1"

$(Get-DatabaseConfig $loginDb "data/login/updates")

$(Get-CommonConfig "login" $loginWebPort)

playerManager =
(
	port = $loginPlayerPort
	maxCount = $(if ($PasswordLogins) { 5000 } else { 100 })
)

realmManager =
(
	port = $loginRealmPort
	maxCount = 16
)
"@
	$realmProcesses = @(@{ Key = "realm"; PlayerPort = $realmPlayerPort })
	Set-RealmConfig "realm" $realmPlayerPort $realmWorldPort $(if ($Workers) { $hubCluster })
	for ($i = 1; $i -le $Workers; $i++)
	{
		$playerPort = $workerPlayerPort + $i - 1
		$realmProcesses += @{ Key = "worker$i"; Name = "LOADWORKER$i"; PlayerPort = $playerPort }
		Set-RealmConfig "worker$i" $playerPort ($workerLinkPort + $i - 1) @"
cluster =
(
	role = "worker"
	hubAddress = "127.0.0.1"
	hubPort = $realmWorldPort
	name = "LOADWORKER$i"
	passwordHash = "$(Get-Sha1Hex "LOADWORKER${i}:$workerPassword")"
	clientAddress = "127.0.0.1"
	clientPort = $playerPort
	internalAddress = "127.0.0.1"
)
"@
	}

	Write-Host "Starting login and realm server..."
	$login = Start-E2eServer -ExePath $loginExe -Arguments @("-c", "`"$runtime/login.cfg`"") -WorkingDirectory (Join-Path $runtime "login") -StdoutPath (Join-Path $runtime "login.out.log")
	$started += $login
	Wait-HttpReady -Url "http://127.0.0.1:$loginWebPort/uptime" -User $webUser -Password $webPassword -TimeoutSec 60 -Description "login server"
	Invoke-RestForm -Url "http://127.0.0.1:$loginWebPort/create-realm" -User $webUser -Password $webPassword -Form @{ id = $realmName; password = $realmPassword; address = "127.0.0.1"; port = $realmPlayerPort } | Out-Null

	# With -PlayedWorkers this is one process at first: somebody has to make the template character.
	$realm = Start-Realm
	$started += $realm
	$realmProcesses[0].Process = $realm
	if ($PasswordLogins)
	{
		$exitCode = Measure-Logins $login
		Write-Host "Exit code $exitCode, files in $runtime ($Name.*)"
		# The servers are stopped below all the same.
		exit $exitCode
	}
	foreach ($i in 1..$Nodes)
	{
		Invoke-RestForm -Url "http://127.0.0.1:$realmWebPort/create-world" -User $webUser -Password $webPassword -Form @{ id = "LOADNODE$i"; password = $nodePassword } | Out-Null
	}

	if ($Workers)
	{
		foreach ($process in $realmProcesses | Select-Object -Skip 1)
		{
			Invoke-RestForm -Url "http://127.0.0.1:$realmWebPort/create-worker" -User $webUser -Password $webPassword -Form @{ id = $process.Name; password = $workerPassword } | Out-Null
			$process.Process = Start-E2eServer -ExePath $realmExe -Arguments @("-c", "`"$runtime/$($process.Key).cfg`"") -WorkingDirectory (Join-Path $runtime $process.Key) -StdoutPath (Join-Path $runtime "$($process.Key).out.log")
			$started += $process.Process
		}
		Wait-RealmWorkers -RealmRestUrl "http://127.0.0.1:$realmWebPort" -User $webUser -Password $webPassword -Count $Workers -TimeoutSec 60
	}
	$clientAddresses = ($realmProcesses | Where-Object { -not $Workers -or $_.Key -ne "realm" } | ForEach-Object { "127.0.0.1:$($_.PlayerPort)" }) -join ","

	$common = @("--data", "`"$dataDir`"", "--realm", $clientAddresses, "--world", "127.0.0.1:$realmWorldPort")

	Write-Host "Creating $Clients accounts and characters..."
	$seed = (Get-Content (Join-Path $PSScriptRoot "seed.sql") -Raw).Replace("{login}", $loginDb).Replace("{clients}", "$Clients").Replace("{sessionKey}", $sessionKey)
	Invoke-Mysql -Sql $seed | Out-Null

	# The realm itself makes the template, so it is a character as players have it.
	$prepareLog = Join-Path $runtime "prepare.log"
	$prepare = Invoke-Tool ($common + "--prepare") $prepareLog
	if (-not $prepare.WaitForExit(90000)) { $prepare.Kill() }
	if ($prepare.ExitCode -ne 0) { throw "The template character was not created: $(Get-Content $prepareLog -Tail 3)" }

	$template = [int](Invoke-Mysql -Database $realmDb -Sql "SELECT MAX(id) FROM characters;" | Select-Object -Last 1)
	$columns = Invoke-Mysql -Sql "SELECT COLUMN_NAME FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = '$realmDb' AND TABLE_NAME = 'characters' ORDER BY ORDINAL_POSITION;" | Select-Object -Skip 1
	$letters = (3, 2, 1, 0 | ForEach-Object { "CHAR(97 + FLOOR((n - 1) / $([math]::Pow(26, $_))) % 26)" }) -join ", "
	$values = ($columns | ForEach-Object {
		switch ("$_")
		{
			"id" { "$template + n - 1" }
			"account_id" { "a.id" }
			"name" { "CONCAT('Load', $letters)" }
			default { "t.``$_``" }
		} }) -join ", "
	$names = ($columns | ForEach-Object { "``$_``" }) -join ", "
	$clone = @("SET SESSION cte_max_recursion_depth = 1000000; SET SESSION foreign_key_checks = 0;")
	if ($Clients -gt 1)
	{
		$clone += "INSERT INTO ``$realmDb``.``characters`` ($names) WITH RECURSIVE numbers AS (SELECT 2 AS n UNION ALL SELECT n + 1 FROM numbers WHERE n < $Clients) SELECT $values FROM numbers JOIN ``$loginDb``.``account`` a ON a.username = CONCAT('LOAD', LPAD(n, GREATEST(5, LENGTH(n)), '0')) JOIN ``$realmDb``.``characters`` t ON t.id = $template;"
		# Played workers load no characters, so theirs have neither items nor spells.
		if (-not $PlayedWorkers) { $clone += Get-CloneStatements $template }
	}
	Invoke-Mysql -Sql ($clone -join "`n") | Out-Null

	if ($PlayedWorkers)
	{
		# Groups and guilds are read at the start, so the hub starts afterwards.
		Stop-Process -Id $realm.Id -Force
		$realm.WaitForExit()
		$social = Get-Content (Join-Path $PSScriptRoot "social.sql") -Raw
		$replacements = @{ realm = $realmDb; template = $template; clients = $Clients; groupSize = $groupSize; grouped = [math]::Floor([math]::Floor($Clients * $groupedPercent / 100) / $groupSize) * $groupSize;
			guildSize = $GuildSize; guildPercent = $GuildPercent; allPermissions = $guildPermissions; friends = $Friends }
		foreach ($key in $replacements.Keys) { $social = $social.Replace("{$key}", "$($replacements[$key])") }
		Invoke-Mysql -Sql $social | Out-Null

		Set-RealmConfig "realm" $realmPlayerPort $realmWorldPort $hubCluster
		$realm = Start-Realm
		$started += $realm
		$realmProcesses[0].Process = $realm
		foreach ($i in 1..$PlayedWorkers)
		{
			Invoke-RestForm -Url "http://127.0.0.1:$realmWebPort/create-worker" -User $webUser -Password $webPassword -Form @{ id = "LOADWORKER$i"; password = $workerPassword } | Out-Null
		}
		$common += @("--play-workers", $PlayedWorkers, "--maps", $Maps, "--first-character", $template, "--group-size", $groupSize, "--grouped-percent", $groupedPercent)
	}

	# Self-test: does the realm take a played node? With played workers the run itself waits for all of them.
	$check = if ($PlayedWorkers) { $null } else { Invoke-Tool ($common + @("--check-node", "--seconds", "3")) (Join-Path $runtime "check.log") }
	$isListed = $false
	while ($check -and -not $check.HasExited)
	{
		$list = (Invoke-WebRequest -Uri "http://127.0.0.1:$realmWebPort/nodes" -Headers (Get-BasicAuthHeader $webUser $webPassword) -UseBasicParsing -TimeoutSec 5).Content
		$isListed = $isListed -or $list -match "LOADNODE1"
		Start-Sleep -Milliseconds 300
	}
	if ($check -and ($check.ExitCode -ne 0 -or -not $isListed)) { throw "The realm does not take the played world node, see $runtime/check.log" }

	Write-Host "Playing $Clients clients on $Nodes nodes..."
	$report = Join-Path $runtime "$Name.json"
	$usageFile = Join-Path $runtime "$Name-usage.json"
	Remove-Item $report, $usageFile -ErrorAction SilentlyContinue
	$toolLog = Join-Path $runtime "$Name.log"
	$tool = Invoke-Tool ($common + @("--clients", $Clients, "--nodes", $Nodes, "--seconds", $Seconds, "--logins-per-second", $LoginsPerSecond, "--report", "`"$report`"") + @($ToolArguments | Where-Object { $_ })) $toolLog
	$before = $null
	$after = $null
	$killed = $null
	while (-not $tool.HasExited)
	{
		Start-Sleep -Milliseconds 200
		foreach ($process in $realmProcesses) { if ($process.Process.HasExited -and $process -ne $killed) { throw "The $($process.Key) server has ended on its own" } }
		if (-not $before -and (Select-String -Path $toolLog -Pattern "^MEASURING" -Quiet))
		{
			$before = $true
			foreach ($process in $realmProcesses) { $process.Before = Get-Usage $process.Process }
			$toolBefore = Get-Usage $tool
		}
		if ($before -and -not $killed -and $KillWorkerAfter -and $Workers -and ((Get-Date) - $realmProcesses[0].Before.Time).TotalSeconds -ge $KillWorkerAfter)
		{
			$killed = $realmProcesses[-1]
			Stop-Process -Id $killed.Process.Id -Force
			$realmProcesses[0].Killed = Get-Usage $realmProcesses[0].Process
			Write-Host "Killed $($killed.Key) at $(Get-Date -Format HH:mm:ss.fff)"
		}
		if ($before -and -not $killed -and $KillHubAfter -and ($Workers -or $PlayedWorkers) -and ((Get-Date) - $realmProcesses[0].Before.Time).TotalSeconds -ge $KillHubAfter)
		{
			$killed = $realmProcesses[0]
			$killed.After = Get-Usage $killed.Process
			Stop-Process -Id $killed.Process.Id -Force
			# What the workers do is measured from here on.
			foreach ($process in $realmProcesses | Select-Object -Skip 1) { $process.Before = Get-Usage $process.Process }
			Write-Host "Killed $($killed.Key) at $(Get-Date -Format HH:mm:ss.fff)"
			if ($RestartHub)
			{
				$killed.Process = Start-E2eServer -ExePath $realmExe -Arguments @("-c", "`"$runtime/realm.cfg`"") -WorkingDirectory (Join-Path $runtime "realm") -StdoutPath (Join-Path $runtime "realm-restarted.out.log")
				$started += $killed.Process
				$killed.Before = Get-Usage $killed.Process
				$killed = "the first hub"
			}
		}
		# The load of the first 15 seconds after it: the characters of the lost worker are written by the others.
		if ($realmProcesses[0].Killed -and -not $realmProcesses[0].Recovered -and ((Get-Date) - $realmProcesses[0].Killed.Time).TotalSeconds -ge 15)
		{
			$realmProcesses[0].Recovered = Get-Usage $realmProcesses[0].Process
		}
		if ($before -and -not $after -and (Select-String -Path $toolLog -Pattern "^MEASURED" -Quiet))
		{
			$after = $true
			foreach ($process in $realmProcesses | Where-Object { $_ -ne $killed }) { $process.After = Get-Usage $process.Process }
			$toolAfter = Get-Usage $tool
		}
	}
	$tool.WaitForExit()
	$exitCode = $tool.ExitCode

	if ($after)
	{
		# The hub or the only process of the realm, then every worker.
		$usage = Get-UsageReport $realmProcesses[0].Before $realmProcesses[0].After
		if ($realmProcesses[0].Recovered)
		{
			$usage.hubBusiestThreadPercentAfterKill = (Get-UsageReport $realmProcesses[0].Killed $realmProcesses[0].Recovered).realmBusiestThreadPercent
		}
		foreach ($process in $realmProcesses | Select-Object -Skip 1 | Where-Object { $_ -ne $killed })
		{
			$worker = Get-UsageReport $process.Before $process.After
			$usage["$($process.Key)CpuPercentOfOneCore"] = $worker.realmCpuPercentOfOneCore
			$usage["$($process.Key)BusiestThreadPercent"] = $worker.realmBusiestThreadPercent
			$usage["$($process.Key)MemoryMB"] = $worker.realmMemoryMB
		}
		$usage.toolCpuPercentOfOneCore = [math]::Round(($toolAfter.Total - $toolBefore.Total) / ($toolAfter.Time - $toolBefore.Time).TotalSeconds * 100, 1)
		$usage.machineCores = [Environment]::ProcessorCount
		$usage | ConvertTo-Json | Set-Content $usageFile -Encoding UTF8
		$usage | Format-Table -HideTableHeaders | Out-String | Write-Host
		if ($PlayedWorkers -and $exitCode -eq 0 -and $usage.toolCpuPercentOfOneCore -ge 80)
		{
			Write-Host "The tool was at its own limit, so the run does not count"
			$exitCode = 2
		}
	}
	Get-Content $report -ErrorAction SilentlyContinue | Write-Host
	if ($exitCode -eq 0 -and -not $after)
	{
		Write-Host "The processor time was not read, so the run does not count"
		$exitCode = 1
	}
	Write-Host "Exit code $exitCode, files in $runtime ($Name.*)"
}
finally
{
	if ($KeepStack)
	{
		Write-Host "Left running: $(($started | ForEach-Object { "$($_.ProcessName) $($_.Id)" }) -join ', ')"
	}
	else
	{
		foreach ($process in $started)
		{
			if (-not $process.HasExited) { Stop-Process -Id $process.Id -Force }
		}
	}
}
exit $exitCode
