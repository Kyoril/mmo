# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
#
# Shared helpers for the E2E test harness scripts (e2e_up.ps1 / e2e_down.ps1 / e2e_run.ps1).

Set-StrictMode -Version Latest

# Central definition of everything that distinguishes the e2e test stack from the dev stack.
function Get-E2eSettings
{
	$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path

	# MMO_E2E_STACK (1-9) selects a further, independent stack that can run next to the default one:
	# its own ports, databases and runtime directory.
	$stack = 0
	if ($env:MMO_E2E_STACK)
	{
		$stack = [int]$env:MMO_E2E_STACK
		if ($stack -lt 0 -or $stack -gt 9) { throw "MMO_E2E_STACK must be between 0 and 9" }
	}
	$offset = 100 * $stack
	$suffix = if ($stack -gt 0) { "$stack" } else { "" }
	$runtimeDir = if ($stack -gt 0) { "e2e/runtime/stack$stack" } else { "e2e/runtime" }

	return [ordered]@{
		RepoRoot          = $repoRoot
		RuntimeDir        = Join-Path $repoRoot $runtimeDir

		# Test-stack ports (chosen to never collide with the dev stack defaults).
		LoginPlayerPort   = 13724 + $offset   # dev: 3724
		LoginRealmPort    = 16279 + $offset   # dev: 6279
		LoginWebPort      = 18090 + $offset   # dev: 8090
		LoginWebSslPort   = 18091 + $offset
		RealmPlayerPort   = 18129 + $offset   # dev: 8129
		RealmWorldPort    = 16280 + $offset   # dev: 6280
		RealmWebPort      = 18092 + $offset   # dev: 8092
		RealmWebSslPort   = 18093 + $offset
		WorldWebPort      = 18094 + $offset
		WorldWebSslPort   = 18095 + $offset
		World2WebPort     = 18096 + $offset
		World2WebSslPort  = 18097 + $offset
		WorldPlayerPort   = 18140 + $offset   # dev: 8140
		World2PlayerPort  = 18141 + $offset

		# A realm of several processes: the hub has the ports of the realm, the workers their own.
		Worker1PlayerPort = 18150 + $offset
		Worker2PlayerPort = 18151 + $offset
		Worker1LinkPort   = 16290 + $offset
		Worker2LinkPort   = 16291 + $offset

		# Throwaway databases.
		LoginDb           = "mmo_login_e2e$suffix"
		RealmDb           = "mmo_realm_e2e$suffix"

		# REST credentials for the test stack only.
		WebUser           = "mmo-e2e"
		WebPassword       = "e2e-secret"

		# Registration identities (uppercase on purpose: hashes are sha1(UPPERNAME:UPPERPASSWORD)).
		RealmName         = "E2EREALM"
		RealmPassword     = "E2EREALMPASS"
		WorldName         = "E2EWORLD"
		WorldPassword     = "E2EWORLDPASS"
		World2Name        = "E2EWORLD2"
		World2Password    = "E2EWORLD2PASS"

		# Test account (gets GM level 3 so scenarios can use cheat commands).
		AccountName       = "E2EGM"
		AccountPassword   = "E2EGMPASS"
	}
}

# Windows PowerShell 5.1 has no $IsWindows (and strict mode rejects reading it), but it
# only ever runs on Windows.
function Test-OnWindows
{
	if ($PSVersionTable.PSEdition -eq "Desktop")
	{
		return $true
	}
	return [bool]$IsWindows
}

# Executable file name for a CMake target: login_server.exe on Windows, login_server elsewhere.
function Get-ExeName([string]$Name)
{
	if (Test-OnWindows)
	{
		return "$Name.exe"
	}
	return $Name
}

function Get-Sha1Hex([string]$Text)
{
	$sha1 = [System.Security.Cryptography.SHA1]::Create()
	try
	{
		$bytes = $sha1.ComputeHash([System.Text.Encoding]::ASCII.GetBytes($Text))
		return (($bytes | ForEach-Object { $_.ToString("x2") }) -join "")
	}
	finally
	{
		$sha1.Dispose()
	}
}

# Locates the mysql client or aborts with an actionable message.
function Get-MysqlExe
{
	$name = Get-ExeName "mysql"
	$cmd = Get-Command $name -ErrorAction SilentlyContinue
	if ($cmd)
	{
		return $cmd.Source
	}
	if (Test-OnWindows)
	{
		# Try common install locations before giving up.
		$candidates = Get-ChildItem -Path "C:\Program Files\MySQL\*\bin\mysql.exe", "C:\Program Files\MariaDB*\bin\mysql.exe" -ErrorAction SilentlyContinue
		if ($candidates)
		{
			return $candidates[0].FullName
		}
	}
	throw "$name not found on PATH. Install the MySQL/MariaDB client or add it to PATH."
}

function Get-MysqlCredentials
{
	$user = $env:MMO_E2E_MYSQL_USER
	if (-not $user) { $user = "root" }
	$password = $env:MMO_E2E_MYSQL_PASSWORD
	if (-not $password)
	{
		throw "MMO_E2E_MYSQL_PASSWORD environment variable is not set. Set it to the MySQL password for user '$user' (user overridable via MMO_E2E_MYSQL_USER)."
	}
	return @{ User = $user; Password = $password }
}

# Runs a SQL string (or piped script file) through mysql.exe. Throws on non-zero exit.
function Invoke-Mysql
{
	param(
		[Parameter(Mandatory)] [string]$Sql,
		[string]$Database = ""
	)

	$mysql = Get-MysqlExe
	$cred = Get-MysqlCredentials

	$args = @("-u", $cred.User, "-h", "127.0.0.1", "--batch")
	if ($env:MMO_E2E_MYSQL_PORT) { $args += @("-P", $env:MMO_E2E_MYSQL_PORT) }
	if ($Database) { $args += @("--database=$Database") }

	$env:MYSQL_PWD = $cred.Password
	try
	{
		$output = $Sql | & $mysql @args 2>&1
		if ($LASTEXITCODE -ne 0)
		{
			throw "mysql.exe failed (exit $LASTEXITCODE): $output"
		}
		return $output
	}
	finally
	{
		Remove-Item Env:\MYSQL_PWD -ErrorAction SilentlyContinue
	}
}

# Pipes a .sql file into a database, optionally stripping USE statements so full-schema
# baselines land in the throwaway e2e database instead of the dev database they name.
function Invoke-MysqlScriptFile
{
	param(
		[Parameter(Mandatory)] [string]$Path,
		[Parameter(Mandatory)] [string]$Database,
		[switch]$StripUse
	)

	if (-not (Test-Path $Path))
	{
		throw "SQL script not found: $Path"
	}

	$sql = Get-Content $Path -Raw
	if ($StripUse)
	{
		$sql = ($sql -split "`n" | Where-Object { $_ -notmatch '^\s*USE\s' }) -join "`n"
	}
	Invoke-Mysql -Sql $sql -Database $Database | Out-Null
}

function Get-BasicAuthHeader([string]$User, [string]$Password)
{
	$token = [Convert]::ToBase64String([System.Text.Encoding]::ASCII.GetBytes("${User}:${Password}"))
	return @{ Authorization = "Basic $token" }
}

# Polls an HTTP endpoint until it answers 200 or the timeout elapses.
function Wait-HttpReady
{
	param(
		[Parameter(Mandatory)] [string]$Url,
		[Parameter(Mandatory)] [string]$User,
		[Parameter(Mandatory)] [string]$Password,
		[int]$TimeoutSec = 30,
		[string]$Description = $Url
	)

	$headers = Get-BasicAuthHeader $User $Password
	$deadline = (Get-Date).AddSeconds($TimeoutSec)
	while ((Get-Date) -lt $deadline)
	{
		try
		{
			$response = Invoke-WebRequest -Uri $Url -Headers $headers -UseBasicParsing -TimeoutSec 3
			if ($response.StatusCode -eq 200)
			{
				return
			}
		}
		catch
		{
			Start-Sleep -Milliseconds 500
		}
	}
	throw "Timed out after ${TimeoutSec}s waiting for $Description"
}

# Polls text files matching a glob until one contains the given pattern or the timeout
# elapses. Server stdout is buffered, but their file logs (logs/*.log in the server's
# working directory) flush every line, so readiness checks poll those instead.
function Wait-LogContains
{
	param(
		[Parameter(Mandatory)] [string]$PathGlob,
		[Parameter(Mandatory)] [string]$Pattern,
		[int]$TimeoutSec = 30,
		[string]$Description = $Pattern,
		# Only files written at or after this time count: a log from an earlier run that holds the
		# pattern must not report a server ready that is still loading.
		[datetime]$NewerThan = [datetime]::MinValue
	)

	$deadline = (Get-Date).AddSeconds($TimeoutSec)
	while ((Get-Date) -lt $deadline)
	{
		$files = Get-ChildItem -Path $PathGlob -File -ErrorAction SilentlyContinue |
			Where-Object { $_.LastWriteTime -ge $NewerThan }
		foreach ($file in $files)
		{
			if (Select-String -Path $file.FullName -Pattern $Pattern -SimpleMatch -Quiet -ErrorAction SilentlyContinue)
			{
				return
			}
		}
		Start-Sleep -Milliseconds 500
	}
	throw "Timed out after ${TimeoutSec}s waiting for '$Description' in $PathGlob"
}

# Polls the login server's /realms endpoint until the named realm reports is_online.
function Wait-RealmOnline
{
	param(
		[Parameter(Mandatory)] [string]$LoginRestUrl,
		[Parameter(Mandatory)] [string]$User,
		[Parameter(Mandatory)] [string]$Password,
		[Parameter(Mandatory)] [string]$RealmName,
		[int]$TimeoutSec = 30
	)

	$headers = Get-BasicAuthHeader $User $Password
	$deadline = (Get-Date).AddSeconds($TimeoutSec)
	while ((Get-Date) -lt $deadline)
	{
		try
		{
			$response = Invoke-WebRequest -Uri "$LoginRestUrl/realms" -Headers $headers -UseBasicParsing -TimeoutSec 3
			$realms = ($response.Content | ConvertFrom-Json).realms
			foreach ($realm in $realms)
			{
				if ($realm.name -eq $RealmName -and $realm.is_online)
				{
					return
				}
			}
		}
		catch {}
		Start-Sleep -Milliseconds 500
	}
	throw "Timed out after ${TimeoutSec}s waiting for realm '$RealmName' to be online at the login server"
}

# Polls the realm until that many workers have told it where players connect.
function Wait-RealmWorkers
{
	param(
		[Parameter(Mandatory)] [string]$RealmRestUrl,
		[Parameter(Mandatory)] [string]$User,
		[Parameter(Mandatory)] [string]$Password,
		[Parameter(Mandatory)] [int]$Count,
		[int]$TimeoutSec = 30
	)

	$headers = Get-BasicAuthHeader $User $Password
	$deadline = (Get-Date).AddSeconds($TimeoutSec)
	while ((Get-Date) -lt $deadline)
	{
		try
		{
			$response = Invoke-WebRequest -Uri "$RealmRestUrl/workers" -Headers $headers -UseBasicParsing -TimeoutSec 3
			if (@(($response.Content | ConvertFrom-Json).workers | Where-Object { $_.address }).Count -ge $Count)
			{
				# The realm tells the login server once a second. Until then nobody sees the realm.
				Start-Sleep -Seconds 2
				return
			}
		}
		catch {}
		Start-Sleep -Milliseconds 500
	}
	throw "Timed out after ${TimeoutSec}s waiting for $Count realm workers"
}

# POSTs a form to a REST endpoint with basic auth. Throws on HTTP error.
function Invoke-RestForm
{
	param(
		[Parameter(Mandatory)] [string]$Url,
		[Parameter(Mandatory)] [string]$User,
		[Parameter(Mandatory)] [string]$Password,
		[Parameter(Mandatory)] [hashtable]$Form
	)

	$headers = Get-BasicAuthHeader $User $Password
	return Invoke-WebRequest -Uri $Url -Method Post -Headers $headers -Body $Form -UseBasicParsing -TimeoutSec 10
}

# Starts a server executable detached with stdout/stderr captured to files.
function Start-E2eServer
{
	param(
		[Parameter(Mandatory)] [string]$ExePath,
		[Parameter(Mandatory)] [string[]]$Arguments,
		[Parameter(Mandatory)] [string]$WorkingDirectory,
		[Parameter(Mandatory)] [string]$StdoutPath
	)

	if (-not (Test-Path $ExePath))
	{
		throw "Server executable not found: $ExePath (build it first, e.g. cmake --build build -t <target> --config Debug)"
	}

	New-Item -ItemType Directory -Force $WorkingDirectory | Out-Null
	$stderrPath = [System.IO.Path]::ChangeExtension($StdoutPath, ".err.log")
	$startArgs = @{
		FilePath = $ExePath
		ArgumentList = $Arguments
		WorkingDirectory = $WorkingDirectory
		PassThru = $true
		RedirectStandardOutput = $StdoutPath
		RedirectStandardError = $stderrPath
	}
	if (Test-OnWindows)
	{
		$startArgs.WindowStyle = "Hidden"
	}
	$process = Start-Process @startArgs
	return $process
}

# Runs the whole suite as two processes of e2e_run.ps1, each with its own stack: the scenarios of the normal
# stack and those that need a special one. The split is fixed, so the order within a stack is the same in every
# run. Prints both outputs as they come, line by line, and writes one summary.json for both into the first
# stack's log directory. Returns the exit code.
function Invoke-E2eLanes
{
	param(
		[Parameter(Mandatory)] [string]$RunScript,
		[string[]]$LaneArguments = @()
	)

	$s = Get-E2eSettings
	$stackBefore = $env:MMO_E2E_STACK
	$firstStack = if ($stackBefore) { [int]$stackBefore } else { 0 }
	$shellExe = (Get-Process -Id $PID).Path
	$lanes = @()

	try
	{
		foreach ($kind in "normal", "special")
		{
			$env:MMO_E2E_STACK = "$(if ($kind -eq "normal") { $firstStack } elseif ($firstStack -eq 9) { 8 } else { 9 })"
			$logDir = Join-Path (Get-E2eSettings).RuntimeDir "logs"
			New-Item -ItemType Directory -Force -Path $logDir | Out-Null
			$summary = Join-Path $logDir "summary.json"
			# A summary of an earlier run must not speak for a process that dies before it writes its own.
			if (Test-Path $summary) { Remove-Item $summary -Force -Confirm:$false }

			$startArgs = @{
				FilePath = $shellExe
				ArgumentList = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$RunScript`"", "-StackKind", $kind) + $LaneArguments
				WorkingDirectory = $s.RepoRoot
				PassThru = $true
				RedirectStandardOutput = Join-Path $logDir "lane.out.log"
				RedirectStandardError = Join-Path $logDir "lane.err.log"
			}
			if (Test-OnWindows) { $startArgs.WindowStyle = "Hidden" }
			$process = Start-Process @startArgs
			# Windows PowerShell only knows the exit code of a process whose handle was opened while it ran.
			$null = $process.Handle
			$lanes += @{
				Kind = $kind; Stack = $env:MMO_E2E_STACK; Process = $process; Summary = $summary
				Clock = [System.Diagnostics.Stopwatch]::StartNew(); Seconds = $null
				Logs = @(foreach ($path in $startArgs.RedirectStandardOutput, $startArgs.RedirectStandardError) { @{ Path = $path; Position = [long]0; Rest = "" } })
			}
		}

		do
		{
			Start-Sleep -Milliseconds 500
			$running = $false
			foreach ($lane in $lanes)
			{
				# Asked before reading, so that the last read comes after the last line.
				$exited = $lane.Process.HasExited
				foreach ($log in $lane.Logs) { Write-NewLines -Log $log -Prefix "[$($lane.Kind)] " -Last:$exited }
				if (-not $exited) { $running = $true }
				elseif ($null -eq $lane.Seconds) { $lane.Seconds = [math]::Round($lane.Clock.Elapsed.TotalSeconds, 1) }
			}
		} while ($running)
	}
	finally
	{
		# Interrupted: the processes cannot tear down their stacks themselves any more.
		foreach ($lane in $lanes | Where-Object { -not $_.Process.HasExited })
		{
			Stop-Process -Id $lane.Process.Id -Force -Confirm:$false -ErrorAction SilentlyContinue
			$env:MMO_E2E_STACK = $lane.Stack
			& (Join-Path $PSScriptRoot "e2e_down.ps1")
		}
		$env:MMO_E2E_STACK = $stackBefore
	}

	$allGood = $true
	$results = @()
	$laneReports = @()
	foreach ($lane in $lanes)
	{
		$exitCode = $lane.Process.ExitCode
		$laneResults = @()
		if (Test-Path $lane.Summary)
		{
			$laneResults = @((Get-Content $lane.Summary -Raw | ConvertFrom-Json).results | Where-Object { $_ })
		}
		$results += $laneResults
		if ($exitCode -ne 0 -or $laneResults.Count -eq 0) { $allGood = $false }
		$laneReports += [ordered]@{ kind = $lane.Kind; exit_code = $exitCode; scenarios = $laneResults.Count; duration_s = $lane.Seconds }
	}

	$summaryPath = Join-Path (Join-Path $s.RuntimeDir "logs") "summary.json"
	[ordered]@{
		timestamp = (Get-Date -Format "o")
		all_passed = $allGood
		lanes = $laneReports
		results = $results
	} | ConvertTo-Json -Depth 4 | Set-Content -Path $summaryPath -Encoding UTF8

	Write-Host ""
	foreach ($lane in $laneReports)
	{
		Write-Host ("Stack '{0}': {1} scenarios in {2:N0} s (exit {3})" -f $lane.kind, $lane.scenarios, $lane.duration_s, $lane.exit_code)
	}
	foreach ($result in $results | Where-Object { -not $_.passed })
	{
		Write-Host ("FAILED: {0} (exit {1})" -f $result.scenario, $result.exit_code)
	}
	Write-Host ("Suite result: {0} ({1}/{2} scenarios as expected). Summary: {3}" -f `
		$(if ($allGood) { "GREEN" } else { "RED" }), `
		@($results | Where-Object { $_.passed }).Count, $results.Count, $summaryPath)

	return $(if ($allGood) { 0 } else { 1 })
}

# Prints the complete lines a log has gained since the last call; with -Last also an unfinished one.
function Write-NewLines
{
	param(
		[Parameter(Mandatory)] [hashtable]$Log,
		[string]$Prefix = "",
		[switch]$Last
	)

	if (Test-Path $Log.Path)
	{
		# The writer still has the file open.
		$stream = [System.IO.File]::Open($Log.Path, "Open", "Read", "ReadWrite")
		try
		{
			$null = $stream.Seek($Log.Position, "Begin")
			$reader = New-Object System.IO.StreamReader($stream)
			$Log.Rest += $reader.ReadToEnd()
			$Log.Position = $stream.Position
		}
		finally
		{
			$stream.Dispose()
		}
	}

	$lines = @($Log.Rest -split "`r?`n")
	$Log.Rest = $lines[-1]
	foreach ($line in $lines | Select-Object -SkipLast 1) { Write-Host "$Prefix$line" }
	if ($Last -and $Log.Rest)
	{
		Write-Host "$Prefix$($Log.Rest)"
		$Log.Rest = ""
	}
}

Export-ModuleMember -Function Get-E2eSettings, Get-Sha1Hex, Get-MysqlExe, Get-MysqlCredentials, `
	Invoke-Mysql, Invoke-MysqlScriptFile, Get-BasicAuthHeader, Wait-HttpReady, Wait-LogContains, `
	Wait-RealmOnline, Wait-RealmWorkers, Invoke-RestForm, Start-E2eServer, `
	Test-OnWindows, Get-ExeName, Invoke-E2eLanes
