$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildRuntime=[IO.File]::ReadAllText('D:\Dev\BuildMachine\TeamCityRuntime.json')|ConvertFrom-Json
$buildArchive=Join-Path $buildRuntime.Home 'webapps\ROOT\update\buildAgent.zip'
if(-not(Test-Path -LiteralPath $buildArchive)){throw 'The installed TeamCity agent distribution is missing.'}
& (Join-Path $PSScriptRoot 'Install-BuildMutexGuard.ps1')
& (Join-Path $PSScriptRoot 'Configure-UnrealShaders.ps1') -MaximumWorkers 4
$buildAgents=@(@{Role='Editor';Name='ASUS-EditorChecks';Port=9091},@{Role='Light';Name='ASUS-LightChecks';Port=9092})
foreach($buildAgent in $buildAgents){
    $buildHome='D:\DevTools\TeamCity'+$buildAgent.Role+'Agent'
    $buildMarker=Join-Path $buildHome 'RobotDuelOwnedAgent.json'
    if(Test-Path -LiteralPath $buildHome){
        if(-not(Test-Path -LiteralPath $buildMarker)){throw ('Existing worker directory needs review: '+$buildHome)}
        $buildOwner=[IO.File]::ReadAllText($buildMarker)|ConvertFrom-Json
        if($buildOwner.Name -ne $buildAgent.Name){throw 'Existing worker ownership does not match.'}
    }else{
        Expand-Archive -LiteralPath $buildArchive -DestinationPath $buildHome
        $buildWork='D:/Dev/CI/TeamCity'+$buildAgent.Role+'Work'
        $buildTemp='D:/BuildCache/TeamCity'+$buildAgent.Role+'AgentTemp'
        $buildSystem='D:/BuildCache/TeamCity'+$buildAgent.Role+'AgentSystem'
        New-Item -ItemType Directory -Path $buildWork,$buildTemp,$buildSystem -Force|Out-Null
        $buildConfig=@('serverUrl=http://127.0.0.1:8111',('name='+$buildAgent.Name),('ownPort='+$buildAgent.Port),'ownAddress=127.0.0.1',('workDir='+$buildWork),('tempDir='+$buildTemp),('systemDir='+$buildSystem),('system.robotduel.role='+$buildAgent.Role.ToLowerInvariant())) -join "`r`n"
        [IO.File]::WriteAllText((Join-Path $buildHome 'conf\buildAgent.properties'),$buildConfig+"`r`n",[Text.UTF8Encoding]::new($false))
        @{Name=$buildAgent.Name;Role=$buildAgent.Role;Home=$buildHome;CreatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath $buildMarker -Encoding UTF8
    }
    $buildAction=New-ScheduledTaskAction -Execute 'powershell.exe' -Argument ('-NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File D:\Dev\BuildMachine\CI\Start-TeamCityWorker.ps1 -Role '+$buildAgent.Role)
    $buildUser=$env:COMPUTERNAME+'\'+$env:USERNAME
    $buildPrincipal=New-ScheduledTaskPrincipal -UserId $buildUser -LogonType Interactive -RunLevel Limited
    $buildTrigger=New-ScheduledTaskTrigger -AtLogOn -User $buildUser
    $buildSettings=New-ScheduledTaskSettingsSet -ExecutionTimeLimit ([TimeSpan]::Zero) -StartWhenAvailable -Priority 5
    $buildTask='RobotDuel-TeamCity'+$buildAgent.Role+'Agent'
    Register-ScheduledTask -TaskPath '\RobotDuelBuilds\' -TaskName $buildTask -Action $buildAction -Trigger $buildTrigger -Principal $buildPrincipal -Settings $buildSettings -Force|Out-Null
    Start-ScheduledTask -TaskPath '\RobotDuelBuilds\' -TaskName $buildTask
}
@{State='Prepared';ExistingReleaseAgent='ASUS-RobotDuel';AdditionalAgents=$buildAgents;UpdatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json -Depth 5|Set-Content -LiteralPath D:\Dev\BuildMachine\AgentPoolReady.json -Encoding UTF8
