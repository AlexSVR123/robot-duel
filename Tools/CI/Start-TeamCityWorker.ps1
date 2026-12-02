param([Parameter(Mandatory=$true)][ValidateSet('Editor','Light')][string]$Role)
$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildRuntime=[IO.File]::ReadAllText('D:\Dev\BuildMachine\TeamCityRuntime.json')|ConvertFrom-Json
$buildHome='D:\DevTools\TeamCity'+$Role+'Agent'
if(-not(Test-Path -LiteralPath (Join-Path $buildHome 'RobotDuelOwnedAgent.json'))){throw 'The worker must be prepared before it can start.'}
$env:JAVA_HOME=$buildRuntime.JavaHome;$env:JRE_HOME=$buildRuntime.JavaHome;$env:TEAMCITY_JRE=$buildRuntime.JavaHome
$env:TEAMCITY_AGENT_MEM_OPTS='-Xms128m -Xmx512m'
function Get-RoleAgent {
    @(Get-CimInstance Win32_Process|Where-Object{$_.Name -eq 'java.exe' -and $_.CommandLine -match 'jetbrains\.buildServer\.agent\.AgentMain' -and $_.CommandLine -match [regex]::Escape($buildHome)})
}
if((Get-RoleAgent).Count){Write-Output ('ASUS_'+$Role.ToUpperInvariant()+'_AGENT_RUNNING');return}
$buildCommand='"'+(Join-Path $buildHome 'bin\agent.bat')+'" start'
$buildLauncher=Start-Process -FilePath "$env:WINDIR\System32\cmd.exe" -ArgumentList @('/d','/s','/c',('"'+$buildCommand+'"')) -WorkingDirectory $buildHome -WindowStyle Hidden -PassThru -RedirectStandardOutput ('D:\Dev\BuildMachine\Logs\teamcity-'+$Role.ToLowerInvariant()+'-agent-console.log') -RedirectStandardError ('D:\Dev\BuildMachine\Logs\teamcity-'+$Role.ToLowerInvariant()+'-agent-error.log')
[void]$buildLauncher.WaitForExit(180000)
$buildDeadline=[DateTime]::UtcNow.AddMinutes(5)
while(-not(Get-RoleAgent).Count){if([DateTime]::UtcNow -gt $buildDeadline){throw 'The worker process did not start.'};Start-Sleep -Seconds 2}
Write-Output ('ASUS_'+$Role.ToUpperInvariant()+'_AGENT_RUNNING')
