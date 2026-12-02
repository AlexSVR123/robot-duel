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
        # Runtime commands must already be versioned on main. Setup helpers can be reviewed separately.
        foreach($buildRuntimeScript in @(@{Name='Build-Release.ps1';Marker='ASUS_PLAYABLE_BUILD_READY'},@{Name='Publish-Release.ps1';Marker='GITHUB_RELEASE_PUBLISHED'})){
            $buildMainSettings=Invoke-RestMethod -Uri ('https://api.github.com/repos/AlexSVR123/robot-duel/contents/Tools/CI/'+$buildRuntimeScript.Name+'?ref=main') -Headers $buildGhHeaders
            $buildMainSource=[Text.Encoding]::UTF8.GetString([Convert]::FromBase64String(($buildMainSettings.content -replace '\s','')))
            if($buildMainSource -notmatch $buildRuntimeScript.Marker){throw 'The build and publication commands must be merged into main before activation.'}
        }
        $buildOwner=Invoke-PublicationApi 'Get' '/buildTypes/id:RobotDuel_RobotDuelRelease/parameters/robotduel.bootstrap.version'
        if($buildOwner.value -ne '1'){throw 'The release configuration is not owned by the reviewed bootstrap.'}
        $buildValidation=[IO.File]::ReadAllText('D:\Builds\RobotDuel\latest.json')|ConvertFrom-Json
        $buildReleaseDirectory=[IO.Path]::GetFullPath([string]$buildValidation.ReleaseDirectory)
        if(-not$buildReleaseDirectory.StartsWith('D:\Builds\RobotDuel\Releases\',[StringComparison]::OrdinalIgnoreCase)){throw 'Unexpected verified release directory.'}
        $buildManifest=[IO.File]::ReadAllText((Join-Path $buildReleaseDirectory 'release-manifest.json'))|ConvertFrom-Json
        if($buildManifest.version -ne $buildValidation.Version -or $buildManifest.commit -ne $buildValidation.Commit){throw 'The verified Shipping package metadata does not match latest.json.'}
        $buildArchive=Join-Path $buildReleaseDirectory ([IO.Path]::GetFileName([string]$buildManifest.full.name))
        if((Get-FileHash -LiteralPath $buildArchive -Algorithm SHA256).Hash -ne $buildManifest.full.sha256){throw 'The verified Shipping archive has changed; rebuild before activation.'}
        $buildSuccessful=Invoke-PublicationApi 'Get' '/builds?locator=buildType:(id:RobotDuel_RobotDuelRelease),state:finished,status:SUCCESS,count:1&fields=build(id,revisions(revision(version)))'
        if(-not@($buildSuccessful.build|Where-Object{@($_.revisions.revision|Where-Object{$_.version -eq $buildValidation.Commit}).Count}).Count){throw 'A successful TeamCity run for the verified Shipping commit is required before activation.'}
        Invoke-PublicationApi 'Post' '/buildTypes/id:RobotDuel_RobotDuelRelease/parameters' @{name='release.publish';value='true'}|Out-Null
        $buildTriggerRules=@('-:/AGENTS.md','-:/CLAUDE.md','-:/README.md','-:/docs/**','-:/Docs/**','-:/.github/**','-:/.teamcity/**','-:/Tools/CI/README.txt') -join "`n"
        Invoke-PublicationApi 'Put' '/buildTypes/id:RobotDuel_RobotDuelRelease/triggers' @{trigger=@(@{type='vcsTrigger';properties=@{property=@(@{name='branchFilter';value='+:<default>'},@{name='enableQueueOptimization';value='true'},@{name='quietPeriodMode';value='DO_NOT_USE'},@{name='triggerRules';value=$buildTriggerRules})}})}|Out-Null
        Invoke-PublicationApi 'Put' '/buildTypes/id:RobotDuel_RobotDuelRelease/paused' 'false' 'text/plain'|Out-Null
    }
    $buildPublishEnabled=$false;$buildMainEnabled=$false
    try{
        $buildPublish=Invoke-PublicationApi 'Get' '/buildTypes/id:RobotDuel_RobotDuelRelease/parameters/release.publish'
        $buildTriggers=Invoke-PublicationApi 'Get' '/buildTypes/id:RobotDuel_RobotDuelRelease/triggers'
        $buildPaused=Invoke-PublicationApi 'Get' '/buildTypes/id:RobotDuel_RobotDuelRelease/paused' $null 'text/plain'
        $buildPublishEnabled=($buildPublish.value -eq 'true')
        $buildMainEnabled=(([string]$buildPaused).Trim() -eq 'false' -and @($buildTriggers.trigger|Where-Object{$_.type -eq 'vcsTrigger' -and -not$_.disabled}).Count -gt 0)
    }catch{if($Activate){throw}}
    if($Activate -and (-not$buildPublishEnabled -or -not$buildMainEnabled)){throw 'The main trigger and publication settings did not verify.'}
    [ordered]@{State=($(if($Activate){'Activated'}else{'CredentialConfigured'}));Project='RobotDuel';CredentialProject='RobotDuelInfrastructure';PublicationEnabled=$buildPublishEnabled;MainTriggerEnabled=$buildMainEnabled;Repository='AlexSVR123/robot-duel';UpdatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath $buildStatus -Encoding UTF8
}catch{
    $buildMessage=$_.Exception.Message
    if($buildTcRaw){$buildMessage=$buildMessage.Replace($buildTcRaw,'[redacted]')}
    if($buildGhRaw){$buildMessage=$buildMessage.Replace($buildGhRaw,'[redacted]')}
    @{State='Failed';Detail=$buildMessage;ActivationRequested=[bool]$Activate;PublicationEnabled=($(if($Activate){$null}else{$false}))}|ConvertTo-Json|Set-Content -LiteralPath $buildStatus -Encoding UTF8
    exit 1
}finally{$buildTc=$null;$buildGh=$null;$buildTcRaw=$null;$buildGhRaw=$null}
