$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildRuntime=[IO.File]::ReadAllText('D:\Dev\BuildMachine\TeamCityRuntime.json')|ConvertFrom-Json
$env:JAVA_HOME=$buildRuntime.JavaHome
$env:JRE_HOME=$buildRuntime.JavaHome
$env:TEAMCITY_JRE=$buildRuntime.JavaHome
$env:TEAMCITY_DATA_PATH=$buildRuntime.Data
$env:TEAMCITY_SERVER_MEM_OPTS='-Xms512m -Xmx1536m'
$env:TEAMCITY_SERVER_OPTS='-Djava.io.tmpdir=D:\BuildCache\TeamCityTemp'
& (Join-Path $buildRuntime.Home 'bin\teamcity-server.bat') run
if($LASTEXITCODE -ne 0){throw 'TeamCity stopped with a nonzero exit code.'}
