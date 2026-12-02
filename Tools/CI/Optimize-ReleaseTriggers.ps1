$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildRaw=$null
try{
    $buildCredential=Import-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\TeamCitySetupToken.xml'
    $buildRaw=$buildCredential.GetNetworkCredential().Password
    $buildApi='http://127.0.0.1:8111/app/rest/buildTypes/id:RobotDuel_RobotDuelRelease'
    $buildHeaders=@{Authorization=('Bearer '+$buildRaw);Accept='application/json'}
    $buildOwner=Invoke-RestMethod -Uri ($buildApi+'/parameters/robotduel.bootstrap.version') -Headers $buildHeaders
    if($buildOwner.value -ne '1'){throw 'The main release configuration is not owned by this bootstrap.'}
    $buildTriggers=Invoke-RestMethod -Uri ($buildApi+'/triggers') -Headers $buildHeaders
    $buildVcs=@($buildTriggers.trigger|Where-Object {$_.type -eq 'vcsTrigger' -and -not$_.disabled})
    if($buildVcs.Count -ne 1){throw 'Review the main VCS triggers before changing their path rules.'}
    $buildTrigger=$buildVcs[0]
    $buildBefore=@($buildTrigger.properties.property|Where-Object {$_.name -eq 'triggerRules'}|ForEach-Object {$_.value}) -join "`n"
    $buildExclude=@('-:/AGENTS.md','-:/CLAUDE.md','-:/README.md','-:/docs/**','-:/Docs/**','-:/.github/**','-:/.teamcity/**','-:/Tools/CI/README.txt')
    $buildRules=@(@($buildBefore -split "`r?`n"|Where-Object {$_})+$buildExclude|Select-Object -Unique) -join "`n"
    $buildProperties=@($buildTrigger.properties.property|Where-Object {$_.name -ne 'triggerRules'}|ForEach-Object {@{name=$_.name;value=$_.value}})
    $buildProperties+=@{name='triggerRules';value=$buildRules}
    New-Item -ItemType Directory -Path D:\Dev\BuildMachine\Backups -Force|Out-Null
    $buildBackup='D:\Dev\BuildMachine\Backups\ReleaseTriggers-'+(Get-Date -Format yyyyMMdd-HHmmss)+'.json'
    $buildTriggers|ConvertTo-Json -Depth 12|Set-Content -LiteralPath $buildBackup -Encoding UTF8
    $buildBody=@{type=$buildTrigger.type;properties=@{property=$buildProperties}}|ConvertTo-Json -Depth 10
    Invoke-RestMethod -Method Put -Uri ($buildApi+'/triggers/'+$buildTrigger.id) -Headers $buildHeaders -ContentType 'application/json' -Body $buildBody|Out-Null
    $buildReadback=Invoke-RestMethod -Uri ($buildApi+'/triggers/'+$buildTrigger.id) -Headers $buildHeaders
    $buildActual=($buildReadback.properties.property|Where-Object {$_.name -eq 'triggerRules'}).value
    if($buildActual -ne $buildRules){throw 'The main trigger rules did not verify.'}
    @{State='Configured';BuildType='RobotDuel_RobotDuelRelease';TriggerId=$buildTrigger.id;ExcludedOnlyNonRuntimePaths=$buildExclude;PreviousRules=$buildBefore;Rules=$buildActual;BranchChecksUnchanged=$true;Backup=$buildBackup;UpdatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json -Depth 5|Set-Content -LiteralPath D:\Dev\BuildMachine\ReleaseTriggerOptimization.json -Encoding UTF8
}catch{
    $buildMessage=$_.Exception.Message
    if($buildRaw){$buildMessage=$buildMessage.Replace($buildRaw,'[redacted]')}
    @{State='Failed';Detail=$buildMessage}|ConvertTo-Json|Set-Content -LiteralPath D:\Dev\BuildMachine\ReleaseTriggerOptimization.json -Encoding UTF8
    exit 1
}finally{$buildCredential=$null;$buildRaw=$null;$buildHeaders=$null}
