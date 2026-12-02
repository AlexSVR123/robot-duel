param([switch]$AuthorizeOnly)
$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildRaw=$null
try{
    $buildCredential=Import-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\TeamCitySetupToken.xml'
    $buildRaw=$buildCredential.GetNetworkCredential().Password
    $buildApi='http://127.0.0.1:8111/app/rest'
    function Invoke-PoolApi([string]$Method,[string]$Path,$Data=$null,[string]$ContentType='application/json'){
        $buildArguments=@{Method=$Method;Uri=($buildApi+$Path);Headers=@{Authorization=('Bearer '+$buildRaw);Accept=$ContentType};ContentType=$ContentType;TimeoutSec=90}
        if($null -ne $Data){if($ContentType -eq 'application/json'){$buildArguments.Body=$Data|ConvertTo-Json -Depth 15 -Compress}else{$buildArguments.Body=[string]$Data}}
        try{Invoke-RestMethod @buildArguments}catch{
            $buildMessage=$_.Exception.Message
            if($_.ErrorDetails.Message){$buildMessage+=' '+$_.ErrorDetails.Message}
            throw ($Method+' '+$Path+': '+$buildMessage.Replace($buildRaw,'[redacted]'))
        }
    }
    function Get-PoolEntity([string]$Path){try{Invoke-PoolApi 'Get' $Path}catch{if($_.Exception.Message -match '\(404\)|404 Not Found'){return $null};throw}}
    function Pool-Properties($Values){@{property=@($Values.GetEnumerator()|ForEach-Object{@{name=[string]$_.Key;value=[string]$_.Value}})}}
    $buildNames=@('ASUS-RobotDuel','ASUS-EditorChecks','ASUS-LightChecks')
    $buildDeadline=[DateTime]::UtcNow.AddMinutes(10)
    do{
        $buildAgents=Invoke-PoolApi 'Get' '/agents?locator=authorized:any&fields=agent(id,name,connected,authorized,enabled)'
        $buildFound=@($buildAgents.agent|Where-Object{$_.name -in $buildNames -and $_.connected})
        if($buildFound.Count -eq 3){break}
        if([DateTime]::UtcNow -gt $buildDeadline){throw 'All three ASUS workers must connect before pool configuration.'}
        Start-Sleep -Seconds 5
    }while($true)
    foreach($buildAgent in $buildFound){
        Invoke-PoolApi 'Put' ('/agents/id:'+$buildAgent.id+'/authorized') 'true' 'text/plain'|Out-Null
        Invoke-PoolApi 'Put' ('/agents/id:'+$buildAgent.id+'/enabled') 'true' 'text/plain'|Out-Null
    }
    if($AuthorizeOnly){
        @{State='Authorized';Agents=$buildFound|Select-Object id,name,connected;UpdatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json -Depth 5|Set-Content -LiteralPath D:\Dev\BuildMachine\AgentPoolReady.json -Encoding UTF8
        return
    }
    $buildEditor='/buildTypes/id:RobotDuelChecks_EditorTests'
    $buildOwner=Get-PoolEntity ($buildEditor+'/parameters/robotduel.bootstrap.version')
    if($buildOwner.value -ne '1'){throw 'Prepare the owned Editor branch configuration before assigning pool roles.'}
    Invoke-PoolApi 'Put' ($buildEditor+'/agent-requirements') @{'agent-requirement'=@(@{type='equals';properties=(Pool-Properties @{'property-name'='system.agent.name';'property-value'='ASUS-EditorChecks'})})}|Out-Null
    $buildId='RobotDuelChecks_LightChecks';$buildPath='/buildTypes/id:'+$buildId
    if(-not(Get-PoolEntity $buildPath)){
        Invoke-PoolApi 'Post' '/buildTypes' @{id=$buildId;name='Branches - source hygiene and launcher';project=@{id='RobotDuelChecks'}}|Out-Null
        Invoke-PoolApi 'Post' ($buildPath+'/parameters') @{name='robotduel.bootstrap.version';value='1'}|Out-Null
    }else{
        $buildLightOwner=Get-PoolEntity ($buildPath+'/parameters/robotduel.bootstrap.version')
        if($buildLightOwner.value -ne '1'){throw 'The light-check configuration is not owned by this bootstrap.'}
        $buildRunning=Invoke-PoolApi 'Get' ('/builds?locator=buildType:(id:'+$buildId+'),state:running&fields=count')
        if($buildRunning.count){throw 'Wait for the running light check before reconfiguring it.'}
    }
    Invoke-PoolApi 'Put' ($buildPath+'/paused') 'true' 'text/plain'|Out-Null
    if(-not(Get-PoolEntity ($buildPath+'/vcs-root-entries/RobotDuelChecks_Branches'))){Invoke-PoolApi 'Post' ($buildPath+'/vcs-root-entries') @{id='RobotDuelChecks_Branches';'vcs-root'=@{id='RobotDuelChecks_Branches'}}|Out-Null}
    foreach($buildSetting in @{checkoutMode='MANUAL';checkoutDirectory='D:/Dev/CI/RobotDuelLightChecks';maximumNumberOfBuilds='1';branchFilter="+:<default>`n+:feature/*`n+:codex/*";artifactRules='D:/Builds/RobotDuel/LightChecks/%build.number%-%build.vcs.number% => LightReport'}.GetEnumerator()){
        Invoke-PoolApi 'Put' ($buildPath+'/settings/'+$buildSetting.Key) $buildSetting.Value 'text/plain'|Out-Null
    }
    $buildCommand='powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "D:\Dev\BuildMachine\CI\Build-LightCheck.ps1" -Commit %build.vcs.number% -Branch "%teamcity.build.branch%" -BuildNumber %build.number%'
    Invoke-PoolApi 'Put' ($buildPath+'/steps') @{step=@(@{name='Check repository, syntax and launcher';type='simpleRunner';properties=(Pool-Properties @{'script.content'=$buildCommand;'use.custom.script'='true';'teamcity.step.mode'='default';'teamcity.build.workingDir'='D:/Dev/BuildMachine/CI'})})}|Out-Null
    Invoke-PoolApi 'Put' ($buildPath+'/agent-requirements') @{'agent-requirement'=@(@{type='equals';properties=(Pool-Properties @{'property-name'='system.agent.name';'property-value'='ASUS-LightChecks'})})}|Out-Null
    Invoke-PoolApi 'Put' ($buildPath+'/triggers') @{trigger=@(@{type='vcsTrigger';properties=(Pool-Properties @{branchFilter="+:<default>`n+:feature/*`n+:codex/*";enableQueueOptimization='true';quietPeriodMode='USE_DEFAULT'})})}|Out-Null
    $buildRouting=@()
    foreach($buildType in @('RobotDuel_RobotDuelRelease','RobotDuelChecks_EditorTests','RobotDuelChecks_LightChecks')){
        $buildExpected=@{RobotDuel_RobotDuelRelease='ASUS-RobotDuel';RobotDuelChecks_EditorTests='ASUS-EditorChecks';RobotDuelChecks_LightChecks='ASUS-LightChecks'}[$buildType]
        $buildReadyDeadline=[DateTime]::UtcNow.AddMinutes(10)
        do{
            $buildConfiguration=Invoke-PoolApi 'Get' ('/buildTypes/id:'+$buildType+'?fields=id,parameters(property(name)),compatibleAgents(agent(id,name))')
            if($buildType -ne 'RobotDuel_RobotDuelRelease' -and @($buildConfiguration.parameters.property|Where-Object{$_.name -eq 'env.ROBOTDUEL_RELEASE_TOKEN'}).Count){throw 'Validation workers must not inherit the release password parameter.'}
            if(@($buildConfiguration.compatibleAgents.agent|Where-Object{$_.name -eq $buildExpected}).Count){break}
            if([DateTime]::UtcNow -gt $buildReadyDeadline){throw ('Worker update or routing did not become ready for '+$buildType)}
            Start-Sleep -Seconds 5
        }while($true)
        $buildRouting+=@{BuildType=$buildType;Worker=$buildExpected;ReleaseCredentialInherited=($buildType -eq 'RobotDuel_RobotDuelRelease')}
    }
    Invoke-PoolApi 'Put' ($buildPath+'/paused') 'false' 'text/plain'|Out-Null
    $buildVerified=Invoke-PoolApi 'Get' '/agents?locator=authorized:true&fields=agent(id,name,connected,authorized,enabled)'
    @{State='Configured';Agents=@($buildVerified.agent|Where-Object{$_.name -in $buildNames});Routing=$buildRouting;ReleaseCompilerActions=4;EditorCompilerActions=2;ShaderWorkers=4;EditorMinimumFreeGiB=10;UpdatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json -Depth 7|Set-Content -LiteralPath D:\Dev\BuildMachine\AgentPoolReady.json -Encoding UTF8
}catch{
    $buildMessage=$_.Exception.Message
    if($buildRaw){$buildMessage=$buildMessage.Replace($buildRaw,'[redacted]')}
    @{State='Failed';Detail=$buildMessage}|ConvertTo-Json|Set-Content -LiteralPath D:\Dev\BuildMachine\AgentPoolReady.json -Encoding UTF8
    exit 1
}finally{$buildRaw=$null;$buildCredential=$null}
