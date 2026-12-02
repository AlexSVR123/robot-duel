param([switch]$Activate)
$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildStatus='D:\Dev\BuildMachine\PublicationSetup.json'
$buildTcRaw=$null;$buildGhRaw=$null
try {
    if(-not(Test-Path -LiteralPath 'D:\Dev\BuildMachine\Secrets\GitHubReleaseToken.xml')){
        @{State='WaitingForGitHubCredential';PublicationEnabled=$false}|ConvertTo-Json|Set-Content -LiteralPath $buildStatus -Encoding UTF8
        exit 0
    }
    $buildTc=Import-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\TeamCitySetupToken.xml'
    $buildGh=Import-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\GitHubReleaseToken.xml'
    $buildTcRaw=$buildTc.GetNetworkCredential().Password
    $buildGhRaw=$buildGh.GetNetworkCredential().Password
    $buildBase='http://127.0.0.1:8111/app/rest'
    function Invoke-PublicationApi([string]$Method,[string]$Path,$Data=$null,[string]$ContentType='application/json'){
        $buildHeaders=@{Authorization=('Bearer '+$buildTcRaw);Accept=$ContentType}
        $buildArgs=@{Method=$Method;Uri=($buildBase+$Path);Headers=$buildHeaders;ContentType=$ContentType;TimeoutSec=90}
        if($null -ne $Data){if($ContentType -eq 'application/json'){$buildArgs.Body=$Data|ConvertTo-Json -Depth 12 -Compress}else{$buildArgs.Body=[string]$Data}}
        Invoke-RestMethod @buildArgs
    }
    try{$buildParent=Invoke-PublicationApi 'Get' '/projects/id:RobotDuelInfrastructure'}catch{
        if(-not$_.Exception.Response -or [int]$_.Exception.Response.StatusCode -ne 404){throw}
        $buildParent=Invoke-PublicationApi 'Post' '/projects' @{id='RobotDuelInfrastructure';name='Robot Duel infrastructure';parentProject=@{locator='id:_Root'};copyAllAssociatedSettings=$false}
    }
    $buildProject=Invoke-PublicationApi 'Get' '/projects/id:RobotDuel?fields=id,parentProjectId'
    if($buildProject.parentProjectId -ne 'RobotDuelInfrastructure'){
        Invoke-PublicationApi 'Put' '/projects/id:RobotDuel/parentProject' @{id='RobotDuelInfrastructure'}|Out-Null
    }
    # A non-versioned parent keeps the credential scoped to this project hierarchy and out of Git.
    Invoke-PublicationApi 'Post' '/projects/id:RobotDuelInfrastructure/parameters' @{name='env.ROBOTDUEL_RELEASE_TOKEN';type=@{rawValue='password'};value=$buildGhRaw}|Out-Null
    if($Activate){
        $buildGhHeaders=@{Authorization=('Bearer '+$buildGhRaw);Accept='application/vnd.github+json';'User-Agent'='RobotDuel-ASUS-Setup';'X-GitHub-Api-Version'='2022-11-28'}
        $buildMainSettings=Invoke-RestMethod -Uri 'https://api.github.com/repos/AlexSVR123/robot-duel/contents/.teamcity/settings.kts?ref=main' -Headers $buildGhHeaders
        $buildMainSource=[Text.Encoding]::UTF8.GetString([Convert]::FromBase64String(($buildMainSettings.content -replace '\s','')))
        if($buildMainSource -notmatch 'enableMainBuilds' -or $buildMainSource -notmatch 'enablePublishing'){throw 'The reviewed CI configuration must be merged into main before activation.'}
        Invoke-PublicationApi 'Put' '/vcs-roots/id:RobotDuel_Settings/properties/branch' 'refs/heads/main' 'text/plain'|Out-Null
        $buildContext=Invoke-PublicationApi 'Get' '/projects/id:RobotDuel/versionedSettings/contextParameters'
        $buildParameters=@($buildContext.versionedSettingsContextParameter|Where-Object{$_.name -notin @('enableMainBuilds','enablePublishing')})
        $buildParameters+=@(@{name='enableMainBuilds';value='true'},@{name='enablePublishing';value='true'})
        Invoke-PublicationApi 'Post' '/projects/id:RobotDuel/versionedSettings/contextParameters' @{versionedSettingsContextParameter=$buildParameters}|Out-Null
        Invoke-PublicationApi 'Post' '/projects/id:RobotDuel/versionedSettings/checkForChanges'|Out-Null
        Invoke-PublicationApi 'Post' '/projects/id:RobotDuel/versionedSettings/loadSettings'|Out-Null
        $buildConfigs=Invoke-PublicationApi 'Get' '/projects/id:RobotDuel?fields=buildTypes(buildType(id,name))'
        foreach($buildConfig in $buildConfigs.buildTypes.buildType){Invoke-PublicationApi 'Put' ('/buildTypes/id:'+$buildConfig.id+'/paused') 'false' 'text/plain'|Out-Null}
    }
    [ordered]@{State=($(if($Activate){'Activated'}else{'CredentialConfigured'}));Project='RobotDuel';CredentialProject='RobotDuelInfrastructure';PublicationEnabled=[bool]$Activate;Repository='AlexSVR123/robot-duel';UpdatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath $buildStatus -Encoding UTF8
}catch{
    $buildMessage=$_.Exception.Message
    if($buildTcRaw){$buildMessage=$buildMessage.Replace($buildTcRaw,'[redacted]')}
    if($buildGhRaw){$buildMessage=$buildMessage.Replace($buildGhRaw,'[redacted]')}
    @{State='Failed';Detail=$buildMessage;PublicationEnabled=$false}|ConvertTo-Json|Set-Content -LiteralPath $buildStatus -Encoding UTF8
    exit 1
}finally{$buildTc=$null;$buildGh=$null;$buildTcRaw=$null;$buildGhRaw=$null}
