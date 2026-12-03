param(
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$Commit,
    [string]$Branch=$env:ROBOTDUEL_PREVIEW_BRANCH,
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9]{1,12}$')][string]$BuildNumber
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Preview-Common.ps1')
$buildVersion=Get-PreviewVersion $Branch $Commit $BuildNumber
$buildRaw=$null
try {
    # Gate the exact source snapshot before executing any source-controlled game code.
    $buildCredential=Import-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\TeamCitySetupToken.xml'
    $buildRaw=$buildCredential.GetNetworkCredential().Password
    foreach($buildType in @('RobotDuelChecks_EditorTests','RobotDuelChecks_LightChecks')) {
        $buildUri='http://127.0.0.1:8111/app/rest/builds?locator=defaultFilter:false,buildType:(id:'+$buildType+'),branch:(name:'+ $Branch +'),state:finished,status:SUCCESS,count:100&fields=build(id,revisions(revision(version)))'
        $buildChecks=Invoke-RestMethod -Uri $buildUri -Headers @{Authorization=('Bearer '+$buildRaw);Accept='application/json'} -TimeoutSec 60
        if(-not @($buildChecks.build|Where-Object{$_.revisions.revision.version -contains $Commit}).Count){throw ('Exact commit has not passed '+$buildType+'. Run its branch check first.')}
    }
} catch {
    $buildMessage=$_.Exception.Message;if($buildRaw){$buildMessage=$buildMessage.Replace($buildRaw,'[redacted]')};throw $buildMessage
} finally {$buildRaw=$null;$buildCredential=$null}

$buildTrustedRoot=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
& (Join-Path $PSScriptRoot 'Build-Release.ps1') -Commit $Commit -Version $buildVersion -Branch $Branch -Preview -DistributionRoot $buildTrustedRoot
