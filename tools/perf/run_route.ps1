# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
#
# Measures a list of places in one client session: teleports the character from stop to stop, turns the
# camera once around it at each and writes one report per stop. Prints a table sorted like the route.
#
# Examples:
#   powershell -File tools/perf/run_route.ps1 -Label low
#   powershell -File tools/perf/run_route.ps1 -Label medium -Set gxQuality=1 -Only haven
#   powershell -File tools/perf/run_route.ps1 -Label shadows -Only haven_square -Compare "on=RenderShadows:1","off=RenderShadows:0"
#
# The stops are in tools/perf/routes/<Route>.json. The character needs game master rights (worldport,
# settime, godmode), the client must be built with MMO_WITH_DEV_COMMANDS. See run_benchmark.ps1 for the
# other requirements; Config.cfg is backed up and restored in the same way.

param(
	[string]$Configuration = "Release",
	# Client to run, default: the one in bin/<Configuration>. A copy can be measured while the next one is built.
	[string]$Client = "",
	# Folder the client runs in, with its own Config and Logs. Default: the folder of the build, which
	# means the player's own settings and the login of its Config/RunOnce.cfg.
	[string]$ProfileDir = "",
	[string]$Label = "route",
	[string]$Route = "falwyn",
	# Regular expression: only stops whose name matches.
	[string]$Only = "",
	# cvar overrides as "name=value", on top of the base below
	[string[]]$Set = @(),
	# Uncapped, native resolution, Low. Dynamic resolution is off: it would hide what the frame costs.
	[string[]]$Base = @("gxVSync=0", "gxMaxFpsEnabled=0", "gxMaxFpsBkEnabled=0", "gxTargetFpsEnabled=0", "gxRenderScale=1.0", "gxQuality=0", "SoundEnabled=0"),
	[double]$Duration = 12,
	[double]$Warmup = 5,
	[int]$Segments = 8,
	[string]$Time = "12:00",
	# Interleaved comparison variants as "name=cvar:value;cvar:value"
	[string[]]$Compare = @(),
	[double]$Dwell = 0.8,
	[double]$Settle = 0.4,
	[int]$TimeoutSeconds = 540,
	[string]$OutDir = "",
	# Saves a picture of the client window at each stop but possibly the first. To compare two clients, use a
	# Duration that gives the first segment about two seconds.
	[switch]$Screenshots
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$binDir = Join-Path $repoRoot "bin\$Configuration"
$clientExe = if ($Client) { (Resolve-Path $Client).Path } else { Join-Path $binDir "mmo_client.exe" }
if ($ProfileDir) {
	$binDir = (Resolve-Path $ProfileDir).Path
}
if (-not (Test-Path $clientExe)) {
	throw "Client not found: $clientExe"
}

$stops = @((Get-Content (Join-Path $PSScriptRoot "routes\$Route.json") -Raw | ConvertFrom-Json).stops | Where-Object { -not $Only -or $_.name -match $Only })
if ($stops.Count -eq 0) {
	throw "No stop of route '$Route' matches '$Only'"
}

if ([string]::IsNullOrWhiteSpace($OutDir)) {
	$OutDir = Join-Path $PSScriptRoot "results"
}
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$safeLabel = ($Label -replace '[^A-Za-z0-9_\-]', '_')
$runDir = Join-Path $OutDir "$stamp-$safeLabel"
New-Item -ItemType Directory -Force -Path $runDir | Out-Null
$runDir = (Resolve-Path $runDir).Path

$overrideLines = @()
foreach ($assignment in (($Base + $Set) | ForEach-Object { $_ -split ',' } | Where-Object { $_ })) {
	$parts = $assignment.Trim() -split '=', 2
	if ($parts.Count -ne 2 -or [string]::IsNullOrWhiteSpace($parts[0])) {
		throw "Invalid setting '$assignment', expected name=value"
	}
	$overrideLines += "set $($parts[0].Trim()) $($parts[1].Trim())"
}

$variantArgs = ""
for ($i = 0; $i -lt $Compare.Count; $i++) {
	$parts = $Compare[$i] -split '=', 2
	if ($parts.Count -ne 2) {
		throw "Invalid -Compare entry '$($Compare[$i])', expected name=cvar:value;cvar:value"
	}
	$variantArgs += " n$i=$($parts[0]) v$i=$($parts[1])"
}

$execLines = @() + $overrideLines + "enterworld" + "then 1 godmode 1" + "then settime $Time 0"
foreach ($stop in $stops) {
	$reportPath = (Join-Path $runDir "$($stop.name).json") -replace '\\', '/'
	$execLines += "then worldport $($stop.map) $($stop.x) $($stop.y) $($stop.z) $($stop.facing)"
	# A dead character neither runs nor looks like a player, and it stays dead from one session to the next.
	$execLines += "then 1 revive"
	# The answer of the server takes a moment; a benchmark that starts before it would be cut off.
	if ($stop.run) {
		# Runs straight ahead instead of turning on the spot, which shows the stutter of loading the world.
		$execLines += "then 2 speed $($stop.run)"
		$execLines += "then $Warmup script MoveForwardStart()"
		$execLines += "then benchmark duration=$Duration warmup=0.5 orbit=0 segments=$Segments label=$($stop.name) timeout=120 quit=0 out=$reportPath"
		$execLines += "then script MoveForwardStop()"
		$execLines += "then speed 7"
	}
	else {
		$execLines += "then 2 benchmark duration=$Duration warmup=$Warmup orbit=360 segments=$Segments dwell=$Dwell settle=$Settle label=$($stop.name) timeout=120 quit=0 out=$reportPath$variantArgs"
	}
}
$execLines += "then quit"
$scriptPath = Join-Path $runDir "route.cfg"
Set-Content -Path $scriptPath -Value $execLines -Encoding ASCII

$configDir = Join-Path $binDir "Config"
$configPath = Join-Path $configDir "Config.cfg"
$backupPath = Join-Path $configDir "Config.cfg.benchmark-backup"
if (Test-Path $backupPath) {
	# A previous run died before restoring. The backup is the player's real config.
	Write-Warning "Restoring Config.cfg from a leftover benchmark backup first."
	Copy-Item $backupPath $configPath -Force
	Remove-Item $backupPath -Force
}
$hadConfig = Test-Path $configPath
if ($hadConfig) {
	Copy-Item $configPath $backupPath -Force
}

# Other programs that work at the same time distort the numbers, above all on a laptop where processor and
# graphics share the power budget. Their share is measured and printed.
$foreignLoad = New-Object System.Collections.Generic.List[double]
$cores = [Environment]::ProcessorCount
$process = $null
try {
	Add-Content -Path $configPath -Value $overrideLines -Encoding ASCII
	$process = Start-Process -FilePath $clientExe -ArgumentList @("-exec", ($scriptPath -replace '\\', '/')) -WorkingDirectory $binDir -PassThru

	$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
	$shot = @{}
	$clientLog = Join-Path $binDir "Logs\Client.log"
	$started = $false
	$lastCpu = $null
	$lastSample = Get-Date
	while (-not $process.HasExited -and (Get-Date) -lt $deadline) {
		Start-Sleep -Milliseconds 500
		$process.Refresh()
		# Without a login there is never a measurement; do not wait for the whole time limit then.
		if (-not $started) {
			# The client writes its log in blocks, so the first report can be there before the log says anything.
			$started = [bool](Select-String -Path $clientLog -Pattern "Benchmark: " -Quiet -ErrorAction SilentlyContinue) -or
				[bool](Get-ChildItem $runDir -Filter *.json)
			if (-not $started -and (Get-Date) -gt $deadline.AddSeconds(90 - $TimeoutSeconds)) {
				Write-Warning "No measurement after 90 s, see $clientLog (login, character, game master rights)."
				break
			}
		}
		if (((Get-Date) - $lastSample).TotalSeconds -ge 3 -and -not $process.HasExited) {
			$total = (Get-CimInstance Win32_PerfFormattedData_PerfOS_Processor -Filter "Name='_Total'").PercentProcessorTime
			$now = $process.TotalProcessorTime.TotalSeconds
			if ($null -ne $lastCpu) {
				$own = 100.0 * ($now - $lastCpu) / (((Get-Date) - $lastSample).TotalSeconds * $cores)
				$foreignLoad.Add([math]::Max(0, $total - $own))
			}
			$lastCpu = $now
			$lastSample = Get-Date
		}
		if ($Screenshots) {
			$done = @(Get-ChildItem $runDir -Filter *.json).Count
			if ($done -lt $stops.Count -and -not $shot.ContainsKey($done)) {
				# The client writes its log in blocks, so a stop is timed from the report of the one before. That is
				# in its first segment, where the camera looks along the facing of the stop.
				$due = $false
				if ($done -eq 0) {
					$due = [bool](Select-String -Path $clientLog -Pattern "Benchmark: recording" -Quiet -ErrorAction SilentlyContinue)
				}
				else {
					$last = (Get-ChildItem $runDir -Filter *.json | Sort-Object LastWriteTime | Select-Object -Last 1).LastWriteTime
					$due = ((Get-Date) - $last).TotalSeconds -ge (2 + $Warmup + 0.5)
				}
				if ($due) {
					$shot[$done] = $true
					& (Join-Path $PSScriptRoot "capture_window.ps1") -ProcessName $process.ProcessName -OutPrefix (Join-Path $runDir $stops[$done].name) -Count 1 | Out-Null
				}
			}
		}
	}
	if (-not $process.HasExited) {
		Write-Warning "Client did not finish in time, terminating it."
		Stop-Process -Id $process.Id -Force
	}
}
finally {
	if ($process -and -not $process.HasExited) {
		Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
	}
	if ($hadConfig) {
		Copy-Item $backupPath $configPath -Force
		Remove-Item $backupPath -Force
	}
	elseif (Test-Path $configPath) {
		Remove-Item $configPath -Force
	}
}

$rows = foreach ($stop in $stops) {
	$path = Join-Path $runDir "$($stop.name).json"
	if (-not (Test-Path $path)) {
		[pscustomobject]@{ Stop = $stop.name; Fps = "missing" }
		continue
	}
	$report = Get-Content $path -Raw | ConvertFrom-Json
	if (-not $report.succeeded) {
		[pscustomobject]@{ Stop = $stop.name; Fps = "failed: $($report.error)" }
		continue
	}
	# The report notes where the character is at the end. A run that got stuck measured standing still.
	$metres = $null
	if ($stop.run) {
		$end = $report.environment.position
		$metres = [math]::Round([math]::Sqrt([math]::Pow($end[0] - $stop.x, 2) + [math]::Pow($end[2] - $stop.z, 2)))
		if ($metres -lt 0.5 * $stop.run * $Duration) {
			[pscustomobject]@{ Stop = $stop.name; Fps = "failed: only $metres m in $Duration s" }
			continue
		}
	}
	$entries = if ($report.type -eq "comparison") { $report.variants } else { @($report) }
	foreach ($entry in $entries) {
		$gpu = @{}
		$entry.metrics | Where-Object { $_.name -like "GPU:*" } | ForEach-Object { $gpu[$_.name.Substring(5)] = $_.avgMs }
		# How many percent of the display's refreshes had no new picture. Only says something with VSync.
		$refreshes = $entry.counters."Display refreshes"
		$repeated = if ($refreshes) { [math]::Round(100 * $entry.counters."Display refreshes without a new frame" / $refreshes, 2) } else { $null }
		$worst = if ($report.segments) { ($report.segments | Measure-Object frameMs -Maximum).Maximum } else { $null }
		[pscustomobject][ordered]@{
			Stop     = if ($entry.name) { "$($stop.name):$($entry.name)" } else { $stop.name }
			Fps      = [math]::Round($entry.summary.avgFps, 1)
			Low1     = [math]::Round($entry.summary.onePercentLowFps, 1)
			P95      = [math]::Round($entry.summary.frameMs.p95, 1)
			Repeated = $repeated
			WorstDir = if ($worst) { [math]::Round($worst, 1) } else { $null }
			Cpu      = [math]::Round($entry.summary.cpuMs.mean, 1)
			Gpu      = [math]::Round($entry.summary.gpuFrameMs.mean, 1)
			Shadow   = [math]::Round($gpu["Shadows"], 2)
			Prepass  = [math]::Round($gpu["Depth prepass"], 2)
			GBuffer  = [math]::Round($gpu["GBuffer"], 2)
			Ssao     = [math]::Round($gpu["SSAO"], 2)
			Light    = [math]::Round($gpu["Lighting"], 2)
			Fog      = [math]::Round($gpu["Volumetric fog"], 2)
			Forward  = [math]::Round($gpu["Forward"], 2)
			Bloom    = [math]::Round($gpu["Bloom"], 2)
			Batches  = [math]::Round($entry.summary.batches.mean)
			Metres   = $metres
		}
	}
}

$load = if ($foreignLoad.Count) { "{0:N0} % average, {1:N0} % peak" -f ($foreignLoad | Measure-Object -Average).Average, ($foreignLoad | Measure-Object -Maximum).Maximum } else { "unknown" }
"$Label | $Time | other programs used the processor: $load"
$rows | Format-Table -AutoSize | Out-String -Width 260
"    reports: $runDir"
