$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildInstallers='D:\Dev\BuildMachine\Installers'
$buildZip=Join-Path $buildInstallers 'postgresql-18.7-2-windows-x64-binaries.zip'
$buildHash='74f3740a2e7844118857f297c2067d226f8f2b0652de96022ce54bb27cd60a79'
if(-not(Test-Path -LiteralPath $buildZip)){
    & curl.exe -fsSL --retry 2 -o $buildZip 'https://get.enterprisedb.com/postgresql/postgresql-18.7-2-windows-x64-binaries.zip'
    if($LASTEXITCODE -ne 0){throw 'PostgreSQL download failed.'}
}
if((Get-FileHash -LiteralPath $buildZip -Algorithm SHA256).Hash -ne $buildHash){throw 'PostgreSQL archive checksum failed.'}
$buildPgRoot='D:\DevTools\PostgreSQL18'
if(-not(Test-Path -LiteralPath (Join-Path $buildPgRoot 'pgsql\bin\postgres.exe'))){
    New-Item -ItemType Directory -Path $buildPgRoot -Force|Out-Null
    Expand-Archive -LiteralPath $buildZip -DestinationPath $buildPgRoot -Force
}
$buildJdbc='D:\Dev\BuildMachine\TeamCityData\lib\jdbc'
New-Item -ItemType Directory -Path $buildJdbc -Force|Out-Null
$buildJdbcFile=Join-Path $buildJdbc 'postgresql-42.7.15.jar'
if(-not(Test-Path -LiteralPath $buildJdbcFile)){
    & curl.exe -fsSL --retry 2 -o $buildJdbcFile 'https://jdbc.postgresql.org/download/postgresql-42.7.15.jar'
    if($LASTEXITCODE -ne 0){throw 'PostgreSQL JDBC driver download failed.'}
}
[ordered]@{Version='18.7';Home=(Join-Path $buildPgRoot 'pgsql');Data='D:\Dev\BuildMachine\PostgresData';Port=5432;ArchiveSHA256=$buildHash;JdbcSHA256=(Get-FileHash -LiteralPath $buildJdbcFile -Algorithm SHA256).Hash}|ConvertTo-Json|Set-Content -LiteralPath 'D:\Dev\BuildMachine\PostgresRuntime.json' -Encoding UTF8
$buildUser=$env:COMPUTERNAME+'\'+$env:USERNAME
$buildAction=New-ScheduledTaskAction -Execute "$env:WINDIR\System32\WindowsPowerShell\v1.0\powershell.exe" -Argument '-NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File D:\Dev\BuildMachine\CI\Initialize-Postgres.ps1'
$buildPrincipal=New-ScheduledTaskPrincipal -UserId $buildUser -LogonType Interactive -RunLevel Limited
$buildSettings=New-ScheduledTaskSettingsSet -ExecutionTimeLimit ([TimeSpan]::FromMinutes(20)) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
Register-ScheduledTask -TaskName RobotDuel-InitializePostgres -TaskPath '\RobotDuelBuilds\' -Action $buildAction -Principal $buildPrincipal -Settings $buildSettings -Force|Out-Null
$buildPostgresAction=New-ScheduledTaskAction -Execute "$env:WINDIR\System32\WindowsPowerShell\v1.0\powershell.exe" -Argument '-NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File D:\Dev\BuildMachine\CI\Start-Postgres.ps1'
Register-ScheduledTask -TaskName RobotDuel-Postgres -TaskPath '\RobotDuelBuilds\' -Action $buildPostgresAction -Principal $buildPrincipal -Trigger (New-ScheduledTaskTrigger -AtLogOn -User $buildUser) -Settings (New-ScheduledTaskSettingsSet -ExecutionTimeLimit ([TimeSpan]::Zero) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -StartWhenAvailable -RestartCount 3 -RestartInterval ([TimeSpan]::FromMinutes(1))) -Force|Out-Null
Start-ScheduledTask -TaskName RobotDuel-Postgres -TaskPath '\RobotDuelBuilds\'
Start-ScheduledTask -TaskName RobotDuel-InitializePostgres -TaskPath '\RobotDuelBuilds\'
'POSTGRESQL_FILES_VERIFIED_INITIALIZATION_QUEUED'
