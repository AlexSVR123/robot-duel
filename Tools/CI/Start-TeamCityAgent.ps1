$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildRuntime=[IO.File]::ReadAllText('D:\Dev\BuildMachine\TeamCityRuntime.json')|ConvertFrom-Json
$env:JAVA_HOME=$buildRuntime.JavaHome
$env:JRE_HOME=$buildRuntime.JavaHome
$env:TEAMCITY_JRE=$buildRuntime.JavaHome
$env:TEAMCITY_AGENT_MEM_OPTS='-Xms128m -Xmx512m'
$buildAgent=Join-Path $buildRuntime.Home 'buildAgent'
function Get-BuildAgentProcess {
    @(Get-CimInstance Win32_Process | Where-Object{$_.Name -eq 'java.exe' -and $_.CommandLine -match 'jetbrains\.buildServer\.agent\.AgentMain' -and $_.CommandLine -match [regex]::Escape($buildAgent)})
}
if((Get-BuildAgentProcess).Count){Write-Output 'ASUS_TEAMCITY_AGENT_RUNNING';return}
$buildCommand='"'+(Join-Path $buildAgent 'bin\agent.bat')+'" start'
$buildProcess=Start-Process -FilePath "$env:WINDIR\System32\cmd.exe" -ArgumentList @('/d','/s','/c',('"'+$buildCommand+'"')) -WorkingDirectory $buildAgent -WindowStyle Hidden -PassThru -RedirectStandardOutput 'D:\Dev\BuildMachine\Logs\teamcity-agent-console.log' -RedirectStandardError 'D:\Dev\BuildMachine\Logs\teamcity-agent-console-error.log'
[void]$buildProcess.WaitForExit(180000)
$buildDeadline=[DateTime]::UtcNow.AddMinutes(3)
while(-not(Get-BuildAgentProcess).Count){
    if([DateTime]::UtcNow -gt $buildDeadline){throw 'The ASUS TeamCity build agent did not become available.'}
    Start-Sleep -Seconds 2
}
Write-Output 'ASUS_TEAMCITY_AGENT_RUNNING'
