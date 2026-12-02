$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildStatus='D:\Dev\BuildMachine\TeamCityProjectReady.json'
function Set-SetupStatus([string]$State,$Detail){
    [ordered]@{State=$State;Detail=$Detail;UpdatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $buildStatus -Encoding UTF8
}
try {
    $buildSecret=Import-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\TeamCitySetupToken.xml'
    $buildHeaders=@{Authorization=('Bearer '+$buildSecret.GetNetworkCredential().Password);Accept='application/json'}
    $buildBase='http://127.0.0.1:8111/app/rest'
    function Invoke-SetupApi([string]$Method,[string]$Path,$Data=$null,[string]$ContentType='application/json'){
        $buildRequestHeaders=$buildHeaders.Clone()
        if($ContentType -eq 'text/plain'){$buildRequestHeaders.Accept='text/plain'}
        $buildArgs=@{Method=$Method;Uri=($buildBase+$Path);Headers=$buildRequestHeaders;TimeoutSec=90;ContentType=$ContentType}
        if($null -ne $Data){if($ContentType -eq 'application/json'){$buildArgs.Body=($Data|ConvertTo-Json -Depth 15 -Compress)}else{$buildArgs.Body=[string]$Data}}
        try{Invoke-RestMethod @buildArgs}catch{
            $buildFailure=$_.Exception.Message
            if($_.ErrorDetails -and $_.ErrorDetails.Message){$buildFailure+=' '+$_.ErrorDetails.Message}
            elseif($_.Exception.Response){try{$buildReader=New-Object IO.StreamReader($_.Exception.Response.GetResponseStream());$buildFailure+=' '+$buildReader.ReadToEnd();$buildReader.Dispose()}catch{}}
            $buildFailure=$buildFailure.Replace($buildSecret.GetNetworkCredential().Password,'[redacted]')
            if($buildFailure.Length -gt 2500){$buildFailure=$buildFailure.Substring(0,2500)}
            throw ($Method+' '+$Path+' failed: '+$buildFailure)
        }
    }
    function Get-SetupEntity([string]$Path){
        try{Invoke-SetupApi 'Get' $Path}catch{if($_.Exception.Message -match '\(404\)|404 Not Found'){return $null};throw}
    }
    Set-SetupStatus 'Configuring' 'Authenticating with the owner-provided temporary TeamCity token.'
    $buildServer=Invoke-SetupApi 'Get' '/server'
    $buildProjects=Invoke-SetupApi 'Get' '/projects?fields=project(id,name)'
    $buildOtherProjects=@($buildProjects.project|Where-Object{$_.id -notin @('_Root','RobotDuel')})
    $buildQueuePausedBySetup=$false
    # The Kotlin configuration defaults enableMainBuilds to false during first setup.
    $buildAgentDeadline=[DateTime]::UtcNow.AddMinutes(3)
    do {
        $buildAgents=Invoke-SetupApi 'Get' '/agents?locator=authorized:any&fields=agent(id,name,authorized,connected)'
        $buildAgent=@($buildAgents.agent|Where-Object{$_.name -eq 'ASUS-RobotDuel'})
        if($buildAgent.Count -eq 1){break}
        if([DateTime]::UtcNow -gt $buildAgentDeadline){throw 'The ASUS agent has not registered with TeamCity yet.'}
        Start-Sleep -Seconds 5
    }while($true)
    Invoke-SetupApi 'Put' ('/agents/id:'+$buildAgent[0].id+'/authorized') 'true' 'text/plain'|Out-Null
    $buildProject=Get-SetupEntity '/projects/id:RobotDuel'
    if(-not$buildProject){$buildProject=Invoke-SetupApi 'Post' '/projects' @{id='RobotDuel';name='Robot Duel';parentProject=@{locator='id:_Root'};copyAllAssociatedSettings=$false}}
    # Keep the settings root in the parent so an imported project cannot delete its own source root.
    $buildRoot=Get-SetupEntity '/vcs-roots/id:RobotDuel_Settings'
    if(-not$buildRoot){
        $buildRoot=Invoke-SetupApi 'Post' '/vcs-roots' @{id='RobotDuel_Settings';name='Robot Duel reviewed CI settings';vcsName='jetbrains.git';project=@{id='_Root'};properties=@{property=@(@{name='url';value='https://github.com/AlexSVR123/robot-duel.git'},@{name='branch';value='refs/heads/codex/windows-launcher-ci'},@{name='authMethod';value='ANONYMOUS'})}}
    }
    $buildSettings=@{format='kotlin';synchronizationMode='enabled';allowUIEditing=$true;storeSecureValuesOutsideVcs=$true;portableDsl=$true;showSettingsChanges=$true;vcsRootId='RobotDuel_Settings';buildSettingsMode='alwaysUseCurrent';importDecision='importFromVCS';settingsPath='.teamcity'}
    $buildExistingSettings=Invoke-SetupApi 'Get' '/projects/id:RobotDuel/versionedSettings/config'
    if($buildExistingSettings.format -ne 'kotlin' -or $buildExistingSettings.vcsRootId -ne 'RobotDuel_Settings'){
        Invoke-SetupApi 'Put' '/projects/id:RobotDuel/versionedSettings/config' $buildSettings|Out-Null
    }
    Invoke-SetupApi 'Post' '/projects/id:RobotDuel/versionedSettings/checkForChanges'|Out-Null
    Invoke-SetupApi 'Post' '/projects/id:RobotDuel/versionedSettings/loadSettings'|Out-Null
    Set-SetupStatus 'LoadingSettings' 'ASUS agent authorized. TeamCity is compiling the reviewed Kotlin configuration.'
    $buildSettingsDeadline=[DateTime]::UtcNow.AddMinutes(12)
    do {
        $buildLoaded=Invoke-SetupApi 'Get' '/projects/id:RobotDuel?fields=id,name,buildTypes(buildType(id,name))'
        $buildTypes=@($buildLoaded.buildTypes.buildType)
        if($buildTypes.Count){
            foreach($buildType in $buildTypes){Invoke-SetupApi 'Put' ('/buildTypes/id:'+$buildType.id+'/paused') 'true' 'text/plain'|Out-Null}
            Set-SetupStatus 'ConfiguredPaused' ([ordered]@{Project='RobotDuel';Agent=$buildAgent[0].name;AgentAuthorized=$true;BuildTypes=$buildTypes;SettingsBranch='codex/windows-launcher-ci';PublicationEnabled=$false;QueuePausedBySetup=$buildQueuePausedBySetup;ServerVersion=$buildServer.version})
            exit 0
        }
        if([DateTime]::UtcNow -gt $buildSettingsDeadline){throw 'Kotlin configuration did not load; inspect the project Versioned Settings status.'}
        Start-Sleep -Seconds 5
    }while($true)
}catch{
    Set-SetupStatus 'Failed' $_.Exception.Message
    exit 1
}finally{$buildHeaders=$null;$buildSecret=$null}
