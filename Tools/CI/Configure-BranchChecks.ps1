param([switch]$Activate)
$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildRaw=$null
try{
    $buildCredential=Import-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\TeamCitySetupToken.xml'
    $buildRaw=$buildCredential.GetNetworkCredential().Password
    $buildApi='http://127.0.0.1:8111/app/rest'
    function Invoke-CheckSetup([string]$Method,[string]$Path,$Data=$null,[string]$ContentType='application/json'){
        $buildArguments=@{Method=$Method;Uri=($buildApi+$Path);Headers=@{Authorization=('Bearer '+$buildRaw);Accept=$ContentType};ContentType=$ContentType;TimeoutSec=90}
        if($null -ne $Data){if($ContentType -eq 'application/json'){$buildArguments.Body=$Data|ConvertTo-Json -Depth 15 -Compress}else{$buildArguments.Body=[string]$Data}}
        try{Invoke-RestMethod @buildArguments}catch{
            $buildMessage=$_.Exception.Message
            if($_.ErrorDetails.Message){$buildMessage+=' '+$_.ErrorDetails.Message}
            throw $buildMessage.Replace($buildRaw,'[redacted]')
        }
    }
    function Get-CheckEntity([string]$Path){try{Invoke-CheckSetup 'Get' $Path}catch{if($_.Exception.Message -match '\(404\)|404 Not Found'){return $null};throw}}
    function Check-Properties($Values){@{property=@($Values.GetEnumerator()|ForEach-Object{@{name=[string]$_.Key;value=[string]$_.Value}})}}
    if(-not(Get-CheckEntity '/projects/id:RobotDuelChecks')){
        Invoke-CheckSetup 'Post' '/projects' @{id='RobotDuelChecks';name='Robot Duel branch checks';parentProject=@{id='_Root'};copyAllAssociatedSettings=$false}|Out-Null
    }
    if(-not(Get-CheckEntity '/vcs-roots/id:RobotDuelChecks_Branches')){
        Invoke-CheckSetup 'Post' '/vcs-roots' @{id='RobotDuelChecks_Branches';name='Trusted feature and codex branches';vcsName='jetbrains.git';project=@{id='RobotDuelChecks'};properties=(Check-Properties @{url='https://github.com/AlexSVR123/robot-duel.git';branch='refs/heads/main';'teamcity:branchSpec'="+:refs/heads/(feature/*)`n+:refs/heads/(codex/*)";authMethod='ANONYMOUS'})}|Out-Null
    }
    $buildId='RobotDuelChecks_EditorTests';$buildPath='/buildTypes/id:'+$buildId
    $buildExisting=Get-CheckEntity $buildPath
    if(-not$buildExisting){
        Invoke-CheckSetup 'Post' '/buildTypes' @{id=$buildId;name='Branches - Editor and RobotDuel tests';project=@{id='RobotDuelChecks'}}|Out-Null
        Invoke-CheckSetup 'Post' ($buildPath+'/parameters') @{name='robotduel.bootstrap.version';value='1'}|Out-Null
    }else{
        $buildOwner=Get-CheckEntity ($buildPath+'/parameters/robotduel.bootstrap.version')
        if($buildOwner.value -ne '1'){throw 'The branch-check configuration is not owned by this bootstrap.'}
        $buildRunning=Invoke-CheckSetup 'Get' ('/builds?locator=buildType:(id:'+$buildId+'),state:running&fields=count')
        if($buildRunning.count){throw 'Wait for the running branch check before reconfiguring it.'}
    }
    Invoke-CheckSetup 'Put' '/vcs-roots/id:RobotDuelChecks_Branches/properties/teamcity:branchSpec' "+:refs/heads/(feature/*)`n+:refs/heads/(codex/*)" 'text/plain'|Out-Null
    if(Get-CheckEntity '/vcs-roots/id:RobotDuelChecks_Branches/properties/branchSpec'){
        Invoke-CheckSetup 'Delete' '/vcs-roots/id:RobotDuelChecks_Branches/properties/branchSpec'|Out-Null
    }
    Invoke-CheckSetup 'Put' ($buildPath+'/paused') 'true' 'text/plain'|Out-Null
    if(-not(Get-CheckEntity ($buildPath+'/vcs-root-entries/RobotDuelChecks_Branches'))){Invoke-CheckSetup 'Post' ($buildPath+'/vcs-root-entries') @{id='RobotDuelChecks_Branches';'vcs-root'=@{id='RobotDuelChecks_Branches'}}|Out-Null}
    foreach($buildOption in @{checkoutMode='MANUAL';checkoutDirectory='D:/Dev/CI/RobotDuelChecks';branchFilter="+:feature/*`n+:codex/*";maximumNumberOfBuilds='1';artifactRules='D:/Builds/RobotDuel/Checks/%build.number%-%build.vcs.number%/Report => AutomationReport'}.GetEnumerator()){
        Invoke-CheckSetup 'Put' ($buildPath+'/settings/'+$buildOption.Key) $buildOption.Value 'text/plain'|Out-Null
    }
    $buildCommand='powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "D:\Dev\BuildMachine\CI\Build-Check.ps1" -Commit %build.vcs.number% -Branch "%teamcity.build.branch%" -BuildNumber %build.number%'
    Invoke-CheckSetup 'Put' ($buildPath+'/steps') @{step=@(@{name='Build Editor and run RobotDuel automation';type='simpleRunner';properties=(Check-Properties @{'script.content'=$buildCommand;'use.custom.script'='true';'teamcity.step.mode'='default';'teamcity.build.workingDir'='D:/Dev/BuildMachine/CI'})})}|Out-Null
    Invoke-CheckSetup 'Put' ($buildPath+'/agent-requirements') @{'agent-requirement'=@(@{type='equals';properties=(Check-Properties @{'property-name'='system.agent.name';'property-value'='ASUS-RobotDuel'})})}|Out-Null
    if($Activate){
        Invoke-CheckSetup 'Put' ($buildPath+'/triggers') @{trigger=@(@{type='vcsTrigger';properties=(Check-Properties @{branchFilter="+:feature/*`n+:codex/*";enableQueueOptimization='true';quietPeriodMode='USE_DEFAULT'})})}|Out-Null
    }else{Invoke-CheckSetup 'Put' ($buildPath+'/triggers') @{trigger=@()}|Out-Null}
    $buildConfig=Invoke-CheckSetup 'Get' ($buildPath+'?fields=id,projectId,steps(step(name)),compatibleAgents(agent(name)),parameters(property(name))')
    if(@($buildConfig.parameters.property|Where-Object{$_.name -eq 'env.ROBOTDUEL_RELEASE_TOKEN'}).Count){throw 'Branch checks must not inherit the release credential.'}
    if(-not@($buildConfig.compatibleAgents.agent|Where-Object{$_.name -eq 'ASUS-RobotDuel'}).Count){throw 'ASUS is not compatible with branch checks.'}
    if($Activate){Invoke-CheckSetup 'Put' ($buildPath+'/paused') 'false' 'text/plain'|Out-Null}
    [ordered]@{State=($(if($Activate){'Configured'}else{'ConfiguredPaused'}));BuildType=$buildId;Project='RobotDuelChecks';Branches=@('feature/*','codex/*');Repository='AlexSVR123/robot-duel';ExternalPullRequestRefsEnabled=$false;ReleaseCredentialInherited=$false;PublicationEnabled=$false;UpdatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath D:\Dev\BuildMachine\BranchChecksReady.json -Encoding UTF8
}catch{
    $buildMessage=$_.Exception.Message
    if($buildRaw){$buildMessage=$buildMessage.Replace($buildRaw,'[redacted]')}
    @{State='Failed';Detail=$buildMessage}|ConvertTo-Json|Set-Content -LiteralPath D:\Dev\BuildMachine\BranchChecksReady.json -Encoding UTF8
    exit 1
}finally{$buildRaw=$null;$buildCredential=$null}
