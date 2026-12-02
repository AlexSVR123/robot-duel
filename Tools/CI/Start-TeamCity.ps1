$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildRuntime=[IO.File]::ReadAllText('D:\Dev\BuildMachine\TeamCityRuntime.json')|ConvertFrom-Json
if(Test-Path -LiteralPath 'D:\Dev\BuildMachine\PostgresReady.json'){
    $buildPostgres=[IO.File]::ReadAllText('D:\Dev\BuildMachine\PostgresReady.json')|ConvertFrom-Json
    if($buildPostgres.State -eq 'Ready'){
        $buildDeadline=[DateTime]::UtcNow.AddMinutes(3)
        while(-not(Get-NetTCPConnection -LocalPort 5432 -State Listen -ErrorAction SilentlyContinue)){
            if([DateTime]::UtcNow -gt $buildDeadline){throw 'The PostgreSQL startup task did not become ready.'}
            Start-Sleep -Seconds 2
        }
    }
}
$env:JAVA_HOME=$buildRuntime.JavaHome
$env:JRE_HOME=$buildRuntime.JavaHome
$env:TEAMCITY_JRE=$buildRuntime.JavaHome
$env:TEAMCITY_DATA_PATH=$buildRuntime.Data
$env:TEAMCITY_SERVER_MEM_OPTS='-Xms512m -Xmx1536m'
$env:TEAMCITY_SERVER_OPTS='-Djava.io.tmpdir=D:\BuildCache\TeamCityTemp'
& (Join-Path $buildRuntime.Home 'bin\teamcity-server.bat') run
if($LASTEXITCODE -ne 0){throw 'TeamCity stopped with a nonzero exit code.'}
