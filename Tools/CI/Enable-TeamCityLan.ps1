param([string]$TrustedSubnet='192.168.1.0/24')
$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildAuth=[IO.File]::ReadAllText('D:\Dev\BuildMachine\TeamCityNetworkAuth.json')|ConvertFrom-Json
if($buildAuth.State -ne 'Verified' -or $buildAuth.GuestAccessEnabled){throw 'Verify that TeamCity guest access is disabled first.'}
if(([DateTime]::UtcNow-[DateTime]::Parse($buildAuth.VerifiedUtc).ToUniversalTime()).TotalMinutes -gt 5){throw 'Run Check-TeamCityNetworkAuth.ps1 again before changing network access.'}
$buildNetwork=@(Get-NetIPConfiguration|Where-Object{$_.IPv4DefaultGateway})
if($buildNetwork.Count -ne 1){throw 'Select one active LAN interface before enabling access.'}
if($TrustedSubnet -ne '192.168.1.0/24' -or $buildNetwork[0].IPv4Address.IPAddress -notlike '192.168.1.*'){throw 'Review the trusted LAN subnet for this ASUS before changing its listener.'}
$buildRuntime=[IO.File]::ReadAllText('D:\Dev\BuildMachine\TeamCityRuntime.json')|ConvertFrom-Json
$buildServerXml=Join-Path $buildRuntime.Home 'conf\server.xml'
[xml]$buildConfig=[IO.File]::ReadAllText($buildServerXml)
$buildConnector=@($buildConfig.Server.Service.Connector|Where-Object{[string]$_.port -eq '8111'})
if($buildConnector.Count -ne 1){throw 'The TeamCity HTTP listener is ambiguous.'}
$buildBackup='D:\Dev\BuildMachine\Backups\TeamCityNetwork-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')
New-Item -ItemType Directory -Path $buildBackup -Force|Out-Null
Copy-Item -LiteralPath $buildServerXml -Destination (Join-Path $buildBackup 'server.xml')
$buildRule='RobotDuel-TeamCity-TrustedLAN'
if(Get-NetFirewallRule -Name $buildRule -ErrorAction SilentlyContinue){
    Set-NetFirewallRule -Name $buildRule -Enabled True -Profile Any -Direction Inbound -Action Allow -Protocol TCP -LocalPort 8111 -RemoteAddress $TrustedSubnet -InterfaceAlias $buildNetwork[0].InterfaceAlias|Out-Null
}else{
    New-NetFirewallRule -Name $buildRule -DisplayName 'Robot Duel TeamCity - trusted LAN' -Enabled True -Profile Any -Direction Inbound -Action Allow -Protocol TCP -LocalPort 8111 -RemoteAddress $TrustedSubnet -InterfaceAlias $buildNetwork[0].InterfaceAlias|Out-Null
}
$env:JAVA_HOME=$buildRuntime.JavaHome;$env:JRE_HOME=$buildRuntime.JavaHome;$env:TEAMCITY_JRE=$buildRuntime.JavaHome
$env:TEAMCITY_DATA_PATH=$buildRuntime.Data
& (Join-Path $buildRuntime.Home 'bin\teamcity-server.bat') stop
if($LASTEXITCODE -ne 0){throw 'The graceful TeamCity stop command failed.'}
$buildDeadline=[DateTime]::UtcNow.AddSeconds(50)
while(Get-NetTCPConnection -LocalPort 8111 -State Listen -ErrorAction SilentlyContinue){
    if([DateTime]::UtcNow -gt $buildDeadline){throw 'TeamCity is still listening; the existing configuration was left intact.'}
    Start-Sleep -Seconds 2
}
$buildConnector[0].SetAttribute('address','0.0.0.0')
$buildConfig.Save($buildServerXml)
Start-ScheduledTask -TaskName RobotDuel-TeamCityServer -TaskPath '\RobotDuelBuilds\'
[ordered]@{State='Starting';Url=('http://'+$env:COMPUTERNAME+':8111');IPv4=$buildNetwork[0].IPv4Address.IPAddress;TrustedSubnet=$TrustedSubnet;Interface=$buildNetwork[0].InterfaceAlias;GuestAccessEnabled=$false;ConfigBackup=$buildBackup;UpdatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath D:\Dev\BuildMachine\TeamCityLanReady.json -Encoding UTF8
'TEAMCITY_LAN_START_REQUESTED'
