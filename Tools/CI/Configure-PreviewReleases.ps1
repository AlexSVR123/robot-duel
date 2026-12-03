param([switch]$Activate)
$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildRaw=$null
try {
    $buildCredential=Import-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\TeamCitySetupToken.xml'
    $buildRaw=$buildCredential.GetNetworkCredential().Password
    function Invoke-PreviewSetup([string]$Method,[string]$Path,$Data=$null,[string]$ContentType='application/json') {
        $buildArgs=@{Method=$Method;Uri=('http://127.0.0.1:8111/app/rest'+$Path);Headers=@{Authorization=('Bearer '+$buildRaw);Accept=$ContentType};ContentType=$ContentType;TimeoutSec=90}
        if($null -ne $Data){$buildArgs.Body=if($ContentType -eq 'application/json'){$Data|ConvertTo-Json -Depth 15 -Compress}else{[string]$Data}}
        Invoke-RestMethod @buildArgs
    }
    function Get-PreviewEntity([string]$Path){try{Invoke-PreviewSetup Get $Path}catch{if([int]$_.Exception.Response.StatusCode -eq 404){return $null};throw}}
    function Preview-Properties($Values){@{property=@($Values.GetEnumerator()|ForEach-Object{@{name=[string]$_.Key;value=[string]$_.Value}})}}
    if(-not(Get-PreviewEntity '/projects/id:RobotDuelPreviews')){
        Invoke-PreviewSetup Post '/projects' @{id='RobotDuelPreviews';name='Robot Duel test releases';parentProject=@{id='_Root'}}|Out-Null
    }
    if(-not(Get-PreviewEntity '/vcs-roots/id:RobotDuelPreviews_Branches')){
        Invoke-PreviewSetup Post '/vcs-roots' @{id='RobotDuelPreviews_Branches';name='Owner repository branches';vcsName='jetbrains.git';project=@{id='RobotDuelPreviews'};properties=(Preview-Properties @{url='https://github.com/AlexSVR123/robot-duel.git';branch='refs/heads/main';'teamcity:branchSpec'='+:refs/heads/(*)';authMethod='ANONYMOUS'})}|Out-Null
    }
    $buildPath='/buildTypes/id:RobotDuelPreviews_Playable'
    if(-not(Get-PreviewEntity $buildPath)){
        Invoke-PreviewSetup Post '/buildTypes' @{id='RobotDuelPreviews_Playable';name='Publish playable branch (manual)';project=@{id='RobotDuelPreviews'}}|Out-Null
        Invoke-PreviewSetup Post ($buildPath+'/parameters') @{name='robotduel.preview.version';value='1'}|Out-Null
    }else{
        $buildOwner=Get-PreviewEntity ($buildPath+'/parameters/robotduel.preview.version')
        if($buildOwner.value -ne '1'){throw 'Existing configuration is not owned by this setup.'}
        $buildRunning=Invoke-PreviewSetup Get '/builds?locator=buildType:(id:RobotDuelPreviews_Playable),state:running&fields=count'
        if($buildRunning.count){throw 'Wait for the running preview build before reconfiguring it.'}
    }
    Invoke-PreviewSetup Put ($buildPath+'/paused') 'true' 'text/plain'|Out-Null
    Invoke-PreviewSetup Put ($buildPath+'/parameters/env.ROBOTDUEL_PREVIEW_BRANCH') '%teamcity.build.branch%' 'text/plain'|Out-Null
    if(-not(Get-PreviewEntity ($buildPath+'/vcs-root-entries/RobotDuelPreviews_Branches'))){
        Invoke-PreviewSetup Post ($buildPath+'/vcs-root-entries') @{id='RobotDuelPreviews_Branches';'vcs-root'=@{id='RobotDuelPreviews_Branches'}}|Out-Null
    }
    foreach($buildOption in @{checkoutMode='MANUAL';checkoutDirectory='D:/Dev/CI/RobotDuelPreview';branchFilter="+:*`n-:<default>";maximumNumberOfBuilds='1';buildNumberPattern='%build.counter%'}.GetEnumerator()){
        Invoke-PreviewSetup Put ($buildPath+'/settings/'+$buildOption.Key) $buildOption.Value 'text/plain'|Out-Null
    }
    $buildSteps=@()
    foreach($buildStep in @(@{Name='Build checked source and verify package';Script='Build-Preview.ps1'},@{Name='Publish isolated GitHub prerelease';Script='Publish-Preview.ps1'})){
        $buildCommand='powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "D:\Dev\BuildMachine\CI\Preview\Tools\CI\'+$buildStep.Script+'" -Commit %build.vcs.number% -BuildNumber %build.number%'
        $buildSteps+=@{name=$buildStep.Name;type='simpleRunner';properties=(Preview-Properties @{'script.content'=$buildCommand;'use.custom.script'='true';'teamcity.step.mode'='default';'teamcity.build.workingDir'='D:/Dev/BuildMachine/CI/Preview'})}
    }
    Invoke-PreviewSetup Put ($buildPath+'/steps') @{step=$buildSteps}|Out-Null
    Invoke-PreviewSetup Put ($buildPath+'/triggers') @{trigger=@()}|Out-Null
    Invoke-PreviewSetup Put ($buildPath+'/agent-requirements') @{'agent-requirement'=@(@{type='equals';properties=(Preview-Properties @{'property-name'='system.agent.name';'property-value'='ASUS-RobotDuel'})})}|Out-Null
    $buildConfig=Invoke-PreviewSetup Get ($buildPath+'?fields=id,compatibleAgents(agent(name)),parameters(property(name))')
    if(@($buildConfig.parameters.property|Where-Object{$_.name -eq 'env.ROBOTDUEL_RELEASE_TOKEN'}).Count){throw 'Preview builds must not inherit the release credential.'}
    if(-not@($buildConfig.compatibleAgents.agent|Where-Object{$_.name -eq 'ASUS-RobotDuel'}).Count){throw 'The release worker is not compatible.'}
    if($Activate){Invoke-PreviewSetup Put ($buildPath+'/paused') 'false' 'text/plain'|Out-Null}
    [ordered]@{BuildType='RobotDuelPreviews_Playable';ManualOnly=$true;State=($(if($Activate){'Active'}else{'Paused'}));ReleaseCredentialInherited=$false}|ConvertTo-Json
}catch{
    $buildMessage=$_.Exception.Message;if($_.ErrorDetails.Message){$buildMessage+=' '+$_.ErrorDetails.Message}
    if($buildRaw){$buildMessage=$buildMessage.Replace($buildRaw,'[redacted]')};throw $buildMessage
}finally{$buildRaw=$null;$buildCredential=$null}
