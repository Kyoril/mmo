# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
#
# Runs E2E scenarios against a freshly brought-up test stack and reports a summary.
# This is the single entry point for automated end-to-end verification.
#
# Usage:
#   powershell -File tools/e2e/e2e_run.ps1                       # run all scenarios
#   powershell -File tools/e2e/e2e_run.ps1 -Scenario basics_smoke  # run one scenario
#   powershell -File tools/e2e/e2e_run.ps1 -KeepStack            # leave the stack running
#   powershell -File tools/e2e/e2e_run.ps1 -RealmDelay 300       # late packets of the realm
#   powershell -File tools/e2e/e2e_run.ps1 -Part 2/4             # run every fourth scenario, from the second
#   powershell -File tools/e2e/e2e_run.ps1 -AllOnWorkers         # the realm is a hub and two workers
#   powershell -File tools/e2e/e2e_run.ps1 -Parallel             # all scenarios on two stacks at once (the gate)
#
# To run the parts at the same time, give each its own stack with MMO_E2E_STACK (1-9).
#
# Exit code: 0 if every scenario had its expected result, 1 otherwise.

[CmdletBinding()]
param(
	[ValidateSet("Debug", "RelWithDebInfo", "Release")]
	[string]$BuildConfig = "Debug",
	[string]$Scenario = "",
	[ValidatePattern('^(\d+/\d+)?$')]
	[string]$Part = "",
	# Runs the scenarios of the normal stack and those that need a special one ("-- e2e-stack: ...") at the
	# same time, on two stacks: the one MMO_E2E_STACK names and stack 9 (8 if that is the one named).
	[switch]$Parallel,
	# Only the scenarios of the normal stack, or only those that need a special one.
	[ValidateSet("all", "normal", "special")]
	[string]$StackKind = "all",
	# Hold back what the clients receive from the realm or the world node by this many milliseconds, to
	# find code that relies on an order between the two connections.
	[int]$RealmDelay = 0,
	[int]$NodeDelay = 0,
	# Every kind of stack gets a realm of a hub and two workers. Not part of any gate.
	[switch]$AllOnWorkers,
	[switch]$KeepStack,
	[switch]$NoStack
)

$ErrorActionPreference = "Stop"
Import-Module (Join-Path $PSScriptRoot "e2e_common.psm1") -Force

$s = Get-E2eSettings
$binDir = Join-Path (Join-Path $s.RepoRoot "bin") $BuildConfig
$clientExe = Join-Path $binDir (Get-ExeName "e2e_client")
$scenarioDir = Join-Path $s.RepoRoot "e2e/scenarios"
$logDir = Join-Path $s.RuntimeDir "logs"
$clientConfig = Join-Path $s.RuntimeDir "e2e_client.json"

if ($Parallel)
{
	if ($Scenario -or $Part -or $StackKind -ne "all" -or $KeepStack -or $NoStack)
	{
		throw "-Parallel runs the whole suite and cannot be combined with -Scenario, -Part, -StackKind, -KeepStack or -NoStack"
	}
	$laneArguments = @("-BuildConfig", $BuildConfig, "-RealmDelay", "$RealmDelay", "-NodeDelay", "$NodeDelay")
	if ($AllOnWorkers) { $laneArguments += "-AllOnWorkers" }
	exit (Invoke-E2eLanes -RunScript $PSCommandPath -LaneArguments $laneArguments)
}

# Where the test world node writes bug reports (see e2e_up.ps1); inherited by e2e_client.
$env:MMO_E2E_BUG_DIR = Join-Path $s.RuntimeDir "bugs"

# Scenarios that are EXPECTED to fail (negative controls proving the failure plumbing).
$expectedFailures = @{ "always_fails" = 1 }

if (-not (Test-Path $clientExe))
{
	throw "$(Split-Path -Leaf $clientExe) not found in $binDir. Build it first: cmake --build build -t e2e_client --config $BuildConfig"
}

$delayArgs = @("--realm-delay", "$RealmDelay", "--node-delay", "$NodeDelay")

$scenarios = if ($Scenario)
{
	# A name runs e2e/scenarios/<name>.lua; a path runs that file, e.g. the slow on-demand playtests in
	# e2e/playtests, which the default suite (nightly, /release, /gate full) never picks up.
	$path = if ($Scenario.EndsWith(".lua") -and (Test-Path $Scenario)) { (Resolve-Path $Scenario).Path } else { Join-Path $scenarioDir "$Scenario.lua" }
	if (-not (Test-Path $path)) { throw "Scenario not found: $path" }
	@(Get-Item $path)
}
else
{
	@(Get-ChildItem -Path $scenarioDir -Filter "*.lua" | Sort-Object Name)
}

if ($Part)
{
	[int]$partIndex, [int]$partCount = $Part -split "/"
	if ($partIndex -lt 1 -or $partIndex -gt $partCount) { throw "-Part must be between 1/n and n/n" }
	$scenarios = @(for ($i = $partIndex - 1; $i -lt $scenarios.Count; $i += $partCount) { $scenarios[$i] })
}

if ($scenarios.Count -eq 0)
{
	throw "No scenarios found in $scenarioDir"
}

# Gets the leading comment block of a scenario, which holds its header directives.
function Get-ScenarioHeader([string]$path)
{
	foreach ($line in Get-Content $path)
	{
		if ($line -notmatch '^--') { break }
		$line
	}
}

# Reads a header directive ("-- e2e-<name>: <value>") from a scenario's leading
# comment block. Returns the captured value, or $null if the directive is absent.
function Get-ScenarioDirective([string[]]$headerLines, [string]$name, [string]$valuePattern)
{
	foreach ($line in $headerLines)
	{
		if ($line -match "^--\s*e2e-${name}:\s*($valuePattern)")
		{
			return $Matches[1]
		}
	}
	return $null
}

# The kind of stack a scenario needs: "" for the normal one, "shards" for two world nodes, "proxied" for
# one that players reach through the realm, "direct" for two that they connect to themselves, "onenode" for
# two shards on one node, "workers" for a realm of a hub and two workers with the nodes of "direct".
function Get-ScenarioStack([string]$path)
{
	return [string](Get-ScenarioDirective @(Get-ScenarioHeader $path) 'stack' 'shards|proxied|direct|onenode|merging|mixedmerging|retiring|workers')
}

if ($StackKind -ne "all")
{
	$scenarios = @($scenarios | Where-Object { [bool](Get-ScenarioStack $_.FullName) -eq ($StackKind -eq "special") })
	if ($scenarios.Count -eq 0) { throw "No scenarios for -StackKind $StackKind" }
}

# The stack is brought up again whenever the kind changes, so scenarios of one kind run in a row.
$scenarios = @($scenarios | Sort-Object { Get-ScenarioStack $_.FullName }, Name)
$currentStack = $null

# Starts the extra players a scenario asks for with "-- e2e-companions: <count> <script>": clients that run
# e2e/companions/<script>.lua, each with its own account (GM, unless "-- e2e-companions-gm: 0") and a character
# of this scenario alone, named "Crowd" + its own-character letters + a, b, ...: characters keep their position, so one that
# another scenario has used would start wherever that scenario left it.
# They are added to $companions one by one, so Stop-Companions also finds them if a later one fails.
function Start-Companions([int]$count, [string]$script, [int]$timeoutSeconds, [int]$gmLevel, [string]$nameLetters)
{
	if (-not $nameLetters) { throw "A scenario with e2e-companions needs e2e-own-character, which also names its companions" }
	if ($nameLetters.Length -gt 6) { throw "e2e-own-character '$nameLetters' is too long for a scenario with companions: names have at most 12 letters" }

	$scriptPath = Join-Path $s.RepoRoot "e2e/companions/$script.lua"
	if (-not (Test-Path $scriptPath)) { throw "Companion script not found: $scriptPath" }

	$loginRest = "http://127.0.0.1:$($s.LoginWebPort)"
	for ($i = 1; $i -le $count; $i++)
	{
		$account = "E2ECROWD$i"
		try
		{
			Invoke-RestForm -Url "$loginRest/create-account" -User $s.WebUser -Password $s.WebPassword `
				-Form @{ id = $account; password = $s.AccountPassword } | Out-Null
		}
		catch
		{
			# Left over from an earlier scenario on this stack. If it really is missing, gm-level fails.
			Write-Verbose "create-account ${account}: $_"
		}
		# The login server also reports a level the account has already as an error, and an earlier scenario on
		# this stack may have left any. So every account goes through 0, where the error means nothing.
		foreach ($level in @(0, $gmLevel) | Select-Object -Unique)
		{
			try
			{
				Invoke-RestForm -Url "$loginRest/gm-level" -User $s.WebUser -Password $s.WebPassword `
					-Form @{ account_name = $account; gm_level = $level } | Out-Null
			}
			catch
			{
				if ($level -ne 0) { throw }
			}
		}

		$config = Get-Content $clientConfig -Raw | ConvertFrom-Json
		$config.accountName = $account
		$configPath = Join-Path $s.RuntimeDir "e2e_companion_$i.json"
		$config | ConvertTo-Json | Set-Content -Path $configPath -Encoding UTF8

		$startArgs = @{
			FilePath = $clientExe
			ArgumentList = @(
				"--config", $configPath,
				"--script", $scriptPath,
				"--transcript", (Join-Path $logDir "companion_$i.jsonl"),
				"--character", ("Crowd" + $nameLetters + [char](96 + $i)),
				"--timeout", "$timeoutSeconds",
				# Those in the login queue wait as long as it takes.
				"--connect-timeout", "$timeoutSeconds"
			) + $delayArgs
			WorkingDirectory = $s.RepoRoot
			PassThru = $true
			RedirectStandardOutput = Join-Path $logDir "companion_$i.out.log"
		}
		if (Test-OnWindows)
		{
			$startArgs.WindowStyle = "Hidden"
		}
		$script:companions += Start-Process @startArgs
	}
}

# Never throws: a companion may exit at any moment, and the caller still has to write its summary.
function Stop-Companions
{
	$script:companions | Where-Object { $_ -and -not $_.HasExited } | Stop-Process -Force -ErrorAction SilentlyContinue
	$script:companions = @()
}

$results = @()
$allGood = $true
$companions = @()

try
{
	# Random letter suffix -> fresh character per suite run, isolated from prior state.
	$suffix = -join ((97..122) | Get-Random -Count 5 | ForEach-Object { [char]$_ })

	$first = $true
	foreach ($file in $scenarios)
	{
		$name = $file.BaseName
		$transcript = Join-Path $logDir "$name.jsonl"
		$stack = Get-ScenarioStack $file.FullName
		if (-not $NoStack -and $stack -ne $currentStack)
		{
			Write-Host "Bringing up e2e stack$(if ($stack) { " '$stack'" })..."
			& (Join-Path $PSScriptRoot "e2e_up.ps1") -BuildConfig $BuildConfig -Shards:($stack -in "shards", "direct", "onenode", "merging", "mixedmerging", "retiring", "workers") `
				-AllDirect:($stack -in "direct", "merging", "retiring", "workers") -OneNode:($stack -eq "onenode") -Proxied:($stack -eq "proxied") `
				-Merging:($stack -in "merging", "mixedmerging") `
				-SingleShard:($stack -eq "retiring") -Workers:($AllOnWorkers -or $stack -eq "workers")
			$currentStack = $stack
		}
		$stdout = Join-Path $logDir "$name.out.log"

		# Give the previous session's logout a moment to finish server-side; an
		# immediate reconnect can race the login/realm session cleanup.
		if (-not $first) { Start-Sleep -Milliseconds 1500 }
		$first = $false

		Write-Host "Running scenario '$name'..." -NoNewline
		$sw = [System.Diagnostics.Stopwatch]::StartNew()

		$expected = if ($expectedFailures.ContainsKey($name)) { $expectedFailures[$name] } else { 0 }
		$attempts = 0
		$exitCode = -1

		# Header directives are read once from the scenario's leading comment block.
		$headerLines = @(Get-ScenarioHeader $file.FullName)

		# Scenarios can request a specific character class via a header directive, e.g.
		# "-- e2e-class: 1" (warrior). Each class gets its own character (names must be
		# letters only, so the class id is encoded as a letter suffix).
		$characterName = "Test$suffix"
		$classArgs = @()
		$classDirective = Get-ScenarioDirective $headerLines 'class' '\d+'
		if ($classDirective)
		{
			$classId = [int]$classDirective
			$classArgs = @("--class", "$classId")
			$characterName = "Test$suffix" + [char](97 + $classId)
		}

		# Scenarios that must not share progression state with other scenarios of the
		# same class (e.g. leveling tests) can request a dedicated character via
		# "-- e2e-own-character: <letters>". The letters are appended to the name.
		$ownCharDirective = Get-ScenarioDirective $headerLines 'own-character' '[a-z]+'
		if ($ownCharDirective)
		{
			$characterName += $ownCharDirective
		}

		# Long-running scenarios can extend the client timeout via a header directive,
		# e.g. "-- e2e-timeout: 600" (seconds). Default stays at 120.
		$timeoutSeconds = 120
		$timeoutDirective = Get-ScenarioDirective $headerLines 'timeout' '\d+'
		if ($timeoutDirective)
		{
			$timeoutSeconds = [int]$timeoutDirective
		}

		# Scenarios that need a crowd get extra players, see Start-Companions. They outlive a retry.
		$companionError = $null
		$companionDirective = Get-ScenarioDirective $headerLines 'companions' '\d+\s+\w+'
		if ($companionDirective)
		{
			$companionCount, $companionScript = $companionDirective -split '\s+'
			$companionGmLevel = if ((Get-ScenarioDirective $headerLines 'companions-gm' '[0-3]') -eq "0") { 0 } else { 3 }
			try
			{
				Start-Companions ([int]$companionCount) $companionScript (2 * $timeoutSeconds + 60) $companionGmLevel $ownCharDirective
			}
			catch
			{
				# Only this scenario is lost: the others still have to run, so that one report shows every failure.
				$companionError = "companions did not start: $_"
			}
		}

		while (-not $companionError)
		{
			$attempts++

			# Each scenario runs in a fresh client process with its own character.
			$clientArgs = @{
				FilePath = $clientExe
				ArgumentList = (@(
					"--config", $clientConfig,
					"--script", $file.FullName,
					"--transcript", $transcript,
					"--character", $characterName,
					"--timeout", "$timeoutSeconds"
				) + $classArgs + $delayArgs)
				WorkingDirectory = $s.RepoRoot
				PassThru = $true
				RedirectStandardOutput = $stdout
			}
			if (Test-OnWindows)
			{
				$clientArgs.WindowStyle = "Hidden"
			}
			$process = Start-Process @clientArgs

			# Not with -Wait, which waits for a hub that the scenario started as well. Without the handle there is no exit code.
			$null = $process.Handle
			$process.WaitForExit()

			$exitCode = $process.ExitCode
			if ($exitCode -eq $expected -or $attempts -ge 2)
			{
				break
			}

			# Retry ONCE, and only for infrastructure failures (setup 2 / timeout 3 /
			# disconnect 4). Assertion failures (exit 1) are real regressions and are
			# never retried.
			if ($exitCode -in 2, 3, 4)
			{
				Write-Host " retry (exit $exitCode)..." -NoNewline
				# The second attempt overwrites the logs, and only those of the first show what went wrong.
				foreach ($log in $stdout, $transcript)
				{
					if (Test-Path $log)
					{
						Copy-Item $log ($log -replace '(\.out\.log|\.jsonl)$', '.attempt1$1') -Force
					}
				}
				Start-Sleep -Seconds 3
			}
			else
			{
				break
			}
		}

		$sw.Stop()

		Stop-Companions

		# A scenario that kills a server leaves the stack unusable for the next one.
		if (Get-ScenarioDirective $headerLines 'kills-server' '1') { $currentStack = $null }

		$ok = ($exitCode -eq $expected)
		if (-not $ok) { $allGood = $false }

		$statusText = if ($ok) { "PASS" } else { "FAIL" }
		$detail = if ($companionError) { " ($companionError)" } elseif ($expected -ne 0) { " (negative control, expected exit $expected)" } else { "" }
		Write-Host (" {0} (exit {1}, {2:n1}s){3}" -f $statusText, $exitCode, $sw.Elapsed.TotalSeconds, $detail)

		$results += [ordered]@{
			scenario   = $name
			exit_code  = $exitCode
			expected   = $expected
			passed     = $ok
			attempts   = $attempts
			duration_s = [math]::Round($sw.Elapsed.TotalSeconds, 1)
			transcript = $transcript
		}
	}
}
finally
{
	Stop-Companions

	[ordered]@{
		timestamp = (Get-Date -Format "o")
		all_passed = $allGood
		results = $results
	} | ConvertTo-Json -Depth 4 | Set-Content -Path (Join-Path $logDir "summary.json") -Encoding UTF8

	if (-not $KeepStack -and -not $NoStack)
	{
		Write-Host "Tearing down e2e stack..."
		& (Join-Path $PSScriptRoot "e2e_down.ps1")
	}
}

Write-Host ""
Write-Host ("Suite result: {0} ({1}/{2} scenarios as expected). Summary: {3}" -f `
	$(if ($allGood) { "GREEN" } else { "RED" }), `
	@($results | Where-Object { $_.passed }).Count, $results.Count, (Join-Path $logDir "summary.json"))

exit $(if ($allGood) { 0 } else { 1 })
