$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildRuntime=[IO.File]::ReadAllText('D:\Dev\BuildMachine\TeamCityRuntime.json')|ConvertFrom-Json
$env:JAVA_HOME=$buildRuntime.JavaHome
$env:JRE_HOME=$buildRuntime.JavaHome
$env:TEAMCITY_JRE=$buildRuntime.JavaHome
$env:TEAMCITY_AGENT_MEM_OPTS='-Xms128m -Xmx512m'
$buildAgent=Join-Path $buildRuntime.Home 'buildAgent'
$buildCommand='"'+(Join-Path $buildAgent 'bin\agent.bat')+'" start'
$buildProcess=Start-Process -FilePath "$env:WINDIR\System32\cmd.exe" -ArgumentList @('/d','/s','/c',('"'+$buildCommand+'"')) -WorkingDirectory $buildAgent -WindowStyle Hidden -PassThru -RedirectStandardOutput 'D:\Dev\BuildMachine\Logs\teamcity-agent-console.log' -RedirectStandardError 'D:\Dev\BuildMachine\Logs\teamcity-agent-console-error.log'
$buildProcess.WaitForExit()
if($buildProcess.ExitCode -ne 0){throw 'The ASUS TeamCity build agent stopped with an error.'}
