# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
#
# Starts a MySQL server of its own for tools/realm_load, from the installed program, with its own data and settings. The installed
# server is not touched. See README.md.
#
# Usage:
#   powershell -File tools/realm_load/mysql_instance.ps1 [-Port 23306] [-FlushLogAtCommit 2] [-BufferPoolMB 8192] [-Folder <path>] [-Arguments "..."]
#   powershell -File tools/realm_load/mysql_instance.ps1 -Stop [-Folder <path>] [-Remove]

[CmdletBinding()]
param(
	[int]$Port = 23306,
	# 1: every commit is on the disk before it is confirmed. 2: once per second, so a crash of the machine loses up to a second.
	[ValidateSet(1, 2)]
	[int]$FlushLogAtCommit = 1,
	# 128 is the default of MySQL.
	[int]$BufferPoolMB = 128,
	# Further options of mysqld, separated by spaces.
	[string]$Arguments = "",
	# Where the data is. The disk decides more than the settings, so compare on the same one. Stop needs the same folder.
	[string]$Folder = "",
	[switch]$Stop,
	# With -Stop: deletes the data.
	[switch]$Remove
)

$ErrorActionPreference = "Stop"
Import-Module (Join-Path $PSScriptRoot "../e2e/e2e_common.psm1") -Force

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path
if (-not $Folder) { $Folder = Join-Path $repoRoot "artifacts/realm-load/mysql" }
$initFile = Join-Path $folder "init.sql"
$data = Join-Path $folder "data"
$pidFile = Join-Path $folder "mysqld.pid"
$errorLog = Join-Path $folder "error.log"

# Says that the folder is from this script. Without it nothing in there is used or deleted.
$marker = Join-Path $folder "realm_load_mysql.txt"

# Only for this process, and the same as in run.ps1.
$password = "load-secret"
$env:MMO_E2E_MYSQL_PORT = $Port
$env:MMO_E2E_MYSQL_USER = "root"
$env:MMO_E2E_MYSQL_PASSWORD = $password

# The process this script has started before, or nothing.
function Get-Instance
{
	if (-not (Test-Path $pidFile)) { return $null }
	$process = Get-Process -Id ([int](Get-Content $pidFile -Raw)) -ErrorAction SilentlyContinue
	if ($process -and $process.ProcessName -eq "mysqld") { return $process }
	return $null
}

function Stop-Instance
{
	$process = Get-Instance
	if (-not $process) { return }
	Invoke-Mysql -Sql "SHUTDOWN;" | Out-Null
	if (-not $process.WaitForExit(120000)) { throw "The instance does not stop, see $errorLog" }
	Write-Host "Stopped"
}

if ((Test-Path $folder) -and (Get-ChildItem $folder -Force | Select-Object -First 1) -and -not (Test-Path $marker))
{
	throw "$folder is not empty and not from this script"
}

Stop-Instance
if ($Stop)
{
	if ($Remove -and (Test-Path $folder))
	{
		foreach ($item in @($data, $initFile, $pidFile, $errorLog, $marker))
		{
			if (Test-Path $item) { Remove-Item $item -Recurse -Force }
		}
		if (-not (Get-ChildItem $folder -Force | Select-Object -First 1)) { Remove-Item $folder -Force }
		Write-Host "Deleted the data in $folder"
	}
	exit 0
}

$mysqld = Join-Path (Split-Path (Get-MysqlExe)) (Get-ExeName "mysqld")
if (-not (Test-Path $mysqld)) { throw "$mysqld is missing" }
New-Item -ItemType Directory -Force $folder | Out-Null
Set-Content $marker "Data of tools/realm_load/mysql_instance.ps1. -Stop -Remove deletes it." -Encoding ASCII
if (-not (Test-Path $data))
{
	Write-Host "Creating $data..."
	Set-Content $initFile "ALTER USER 'root'@'localhost' IDENTIFIED BY '$password';" -Encoding ASCII
	$create = Start-Process -FilePath $mysqld -ArgumentList @("--no-defaults", "--initialize-insecure", "--datadir=`"$data`"", "--init-file=`"$initFile`"", "--log-error=`"$errorLog`"") -PassThru -Wait -WindowStyle Hidden
	if ($create.ExitCode -ne 0) { throw "The data could not be created, see $errorLog" }
}

# --no-defaults: the settings of the installed server have no say here. Nobody but this machine can connect.
# --no-monitor: one process instead of two, so that the one noted here is the server.
$options = @("--no-defaults", "--no-monitor", "--datadir=`"$data`"", "--log-error=`"$errorLog`"", "--port=$Port", "--bind-address=127.0.0.1", "--mysqlx=OFF",
	"--max-connections=500", "--innodb-flush-log-at-trx-commit=$FlushLogAtCommit", "--innodb-buffer-pool-size=$($BufferPoolMB)M") + @($Arguments -split " " | Where-Object { $_ })
$process = Start-Process -FilePath $mysqld -ArgumentList $options -PassThru -WindowStyle Hidden
Set-Content $pidFile $process.Id

$deadline = (Get-Date).AddSeconds(60)
while ($true)
{
	if ($process.HasExited) { throw "The instance has ended, see $errorLog" }
	try
	{
		Invoke-Mysql -Sql "SELECT 1;" | Out-Null
		break
	}
	catch
	{
		if ((Get-Date) -gt $deadline) { throw }
		Start-Sleep -Milliseconds 500
	}
}
Write-Host "MySQL $($process.Id) waits on 127.0.0.1:$Port (innodb_flush_log_at_trx_commit = $FlushLogAtCommit, buffer pool $BufferPoolMB MB)"
