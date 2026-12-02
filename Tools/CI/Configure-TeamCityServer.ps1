$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildStatus='D:\Dev\BuildMachine\TeamCityProjectReady.json'
$buildRaw=$null
try {
    $buildCredential=Import-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\TeamCitySetupToken.xml'
    $buildRaw=$buildCredential.GetNetworkCredential().Password
    $buildBase='http://127.0.0.1:8111/app/rest'
    function Invoke-BootstrapApi([string]$Method,[string]$Path,$Data=$null,[string]$ContentType='application/json'){
        $buildHeaders=@{Authorization=('Bearer '+$buildRaw);Accept=$ContentType}
        $buildArgs=@{Method=$Method;Uri=($buildBase+$Path);Headers=$buildHeaders;ContentType=$ContentType;TimeoutSec=90}
        if($null -ne $Data){if($ContentType -eq 'application/json'){$buildArgs.Body=$Data|ConvertTo-Json -Depth 15 -Compress}else{$buildArgs.Body=[string]$Data}}
        try{Invoke-RestMethod @buildArgs}catch{
            $buildMessage=$_.Exception.Message
            if($_.ErrorDetails.Message){$buildMessage+=' '+$_.ErrorDetails.Message}
            throw $buildMessage.Replace($buildRaw,'[redacted]')
        }
    }
    function Get-BootstrapEntity([string]$Path){
        try{Invoke-BootstrapApi 'Get' $Path}catch{if($_.Exception.Message -match '\(404\)|404 Not Found'){return $null};throw}
    }
    function New-BootstrapProperties($Values){
        @{property=@($Values.GetEnumerator()|ForEach-Object{@{name=[string]$_.Key;value=[string]$_.Value}})}
    }
    $buildProject=Get-BootstrapEntity '/projects/id:RobotDuel'
    if(-not$buildProject){$buildProject=Invoke-BootstrapApi 'Post' '/projects' @{id='RobotDuel';name='Robot Duel';parentProject=@{id='_Root'};copyAllAssociatedSettings=$false}}
    $buildAgents=Invoke-BootstrapApi 'Get' '/agents?locator=authorized:any&fields=agent(id,name,connected)'
    $buildAgent=@($buildAgents.agent|Where-Object{$_.name -eq 'ASUS-RobotDuel' -and $_.connected})
    if($buildAgent.Count -ne 1){throw 'One connected ASUS-RobotDuel agent is required.'}
    Invoke-BootstrapApi 'Put' ('/agents/id:'+$buildAgent[0].id+'/authorized') 'true' 'text/plain'|Out-Null
    $buildId='RobotDuel_RobotDuelRelease'
    $buildType=Get-BootstrapEntity ('/buildTypes/id:'+$buildId)
    if($buildType){
        $buildOwner=Get-BootstrapEntity ('/buildTypes/id:'+$buildId+'/parameters/robotduel.bootstrap.version')
        if($buildOwner.value -ne '1'){throw 'An existing build configuration is not owned by this bootstrap; inspect it before changing it.'}
        $buildRunning=Invoke-BootstrapApi 'Get' ('/builds?locator=buildType:(id:'+$buildId+'),state:running&fields=count')
        if($buildRunning.count){throw 'Wait for the current release build to finish before reconfiguring it.'}
    }
    # Use ordinary server configuration. Kotlin DSL remains an optional reviewed example.
    $buildVersioned=Get-BootstrapEntity '/projects/id:RobotDuel/versionedSettings/config'
    if($buildVersioned -and $buildVersioned.synchronizationMode -ne 'disabled'){
        Invoke-BootstrapApi 'Put' '/projects/id:RobotDuel/versionedSettings/config' @{synchronizationMode='disabled'}|Out-Null
    }
    if(-not$buildType){
        $buildType=Invoke-BootstrapApi 'Post' '/buildTypes' @{id=$buildId;name='Main - build, test, playable, GitHub Release';project=@{id='RobotDuel'}}
        Invoke-BootstrapApi 'Post' ('/buildTypes/id:'+$buildId+'/parameters') @{name='robotduel.bootstrap.version';value='1'}|Out-Null
    }
    $buildPath='/buildTypes/id:'+$buildId
    Invoke-BootstrapApi 'Put' ($buildPath+'/paused') 'true' 'text/plain'|Out-Null
    $buildRoot=Get-BootstrapEntity '/vcs-roots/id:RobotDuel_RobotDuelMain'
    if(-not$buildRoot){
        $buildRoot=Invoke-BootstrapApi 'Post' '/vcs-roots' @{id='RobotDuel_RobotDuelMain';name='Robot Duel main';vcsName='jetbrains.git';project=@{id='RobotDuel'};properties=(New-BootstrapProperties @{url='https://github.com/AlexSVR123/robot-duel.git';branch='refs/heads/main';'teamcity:branchSpec'='+:refs/heads/main';authMethod='ANONYMOUS'})}
    }
    Invoke-BootstrapApi 'Put' '/vcs-roots/id:RobotDuel_RobotDuelMain/properties/teamcity:branchSpec' '+:refs/heads/main' 'text/plain'|Out-Null
    # Build-Release checks out an exact detached commit. Retain ignored Unreal build
    # products even when the Git plugin considers that a branch change.
    Invoke-BootstrapApi 'Put' '/vcs-roots/id:RobotDuel_RobotDuelMain/properties/agentCleanPolicy' 'NEVER' 'text/plain'|Out-Null
    if(-not(Get-BootstrapEntity ($buildPath+'/vcs-root-entries/RobotDuel_RobotDuelMain'))){
        Invoke-BootstrapApi 'Post' ($buildPath+'/vcs-root-entries') @{id='RobotDuel_RobotDuelMain';'vcs-root'=@{id='RobotDuel_RobotDuelMain'}}|Out-Null
    }
    foreach($buildSetting in @{checkoutMode='ON_AGENT';checkoutDirectory='D:/Dev/CI/RobotDuel';branchFilter='+:<default>';maximumNumberOfBuilds='1'}.GetEnumerator()){
        Invoke-BootstrapApi 'Put' ($buildPath+'/settings/'+$buildSetting.Key) $buildSetting.Value 'text/plain'|Out-Null
    }
    Invoke-BootstrapApi 'Post' ($buildPath+'/parameters') @{name='release.publish';value='false'}|Out-Null
    $buildStep='powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%teamcity.build.checkoutDir%\Tools\CI\Build-Release.ps1" -Commit %build.vcs.number% -Version main-%build.number%-%build.vcs.number%'
    $buildPublish='powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%teamcity.build.checkoutDir%\Tools\CI\Publish-Release.ps1" -Version main-%build.number%-%build.vcs.number% -Enabled %release.publish%'
    $buildSteps=@{step=@(
        @{id='BUILD_AND_VERIFY';name='Build and verify on ASUS';type='simpleRunner';properties=(New-BootstrapProperties @{'script.content'=$buildStep;'use.custom.script'='true';'teamcity.step.mode'='default'})},
        @{id='PUBLISH_RELEASE';name='Publish verified release';type='simpleRunner';properties=(New-BootstrapProperties @{'script.content'=$buildPublish;'use.custom.script'='true';'teamcity.step.mode'='default'})}
    )}
    Invoke-BootstrapApi 'Put' ($buildPath+'/steps') $buildSteps|Out-Null
    Invoke-BootstrapApi 'Put' ($buildPath+'/agent-requirements') @{'agent-requirement'=@(@{id='ASUS_AGENT';type='equals';properties=(New-BootstrapProperties @{'property-name'='system.agent.name';'property-value'='ASUS-RobotDuel'})})}|Out-Null
    # Trigger activation is a separate operation after the first full build review.
    Invoke-BootstrapApi 'Put' ($buildPath+'/triggers') @{trigger=@()}|Out-Null
    $buildVerified=Invoke-BootstrapApi 'Get' ($buildPath+'?fields=id,name,paused,steps(step(id,name)),compatibleAgents(agent(id,name)),triggers(trigger(id,type))')
    if(-not$buildVerified.paused -or @($buildVerified.steps.step).Count -ne 2 -or @($buildVerified.triggers.trigger).Count){throw 'The paused two-step build configuration did not verify.'}
    if(-not@($buildVerified.compatibleAgents.agent|Where-Object{$_.name -eq 'ASUS-RobotDuel'}).Count){throw 'ASUS is not compatible with the release build configuration.'}
    [ordered]@{State='ConfiguredPaused';ConfigurationMode='server';Project='RobotDuel';BuildType=$buildId;Agent='ASUS-RobotDuel';PublicationEnabled=$false;MainTriggerEnabled=$false;SettingsBootstrap='Tools/CI/Configure-TeamCityServer.ps1';UpdatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath $buildStatus -Encoding UTF8
}catch{
    $buildMessage=$_.Exception.Message
    if($buildRaw){$buildMessage=$buildMessage.Replace($buildRaw,'[redacted]')}
    @{State='Failed';Detail=$buildMessage;UpdatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath $buildStatus -Encoding UTF8
    exit 1
}finally{$buildRaw=$null;$buildCredential=$null}
