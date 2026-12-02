$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
if($env:COMPUTERNAME -ne 'LAPTOP-PJ3JQKN4'){throw 'Run this locally on the ASUS.'}
$buildSecure=Read-Host 'Paste the fine-grained GitHub token for robot-duel (input is hidden)' -AsSecureString
if(-not$buildSecure.Length){throw 'No GitHub token was entered.'}
$buildCredential=New-Object Management.Automation.PSCredential('RobotDuelGitHubRelease',$buildSecure)
try {
    $buildHeaders=@{Authorization=('Bearer '+$buildCredential.GetNetworkCredential().Password);Accept='application/vnd.github+json';'User-Agent'='RobotDuel-ASUS-Setup';'X-GitHub-Api-Version'='2022-11-28'}
    $buildRepo=Invoke-RestMethod -Uri 'https://api.github.com/repos/AlexSVR123/robot-duel' -Headers $buildHeaders
    if($buildRepo.full_name -ne 'AlexSVR123/robot-duel'){throw 'Unexpected repository response.'}
    $buildCredential|Export-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\GitHubReleaseToken.xml'
    [ordered]@{State='Ready';Repository=$buildRepo.full_name;RepositoryMetadataVerified=$true;ProtectedWithWindowsDPAPI=$true;CreatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath 'D:\Dev\BuildMachine\GitHubReleaseAuthorizationReady.json' -Encoding UTF8
    Write-Host 'GitHub release credential saved securely on ASUS. No token was printed.' -ForegroundColor Green
}finally{$buildHeaders=$null;$buildCredential=$null;$buildSecure=$null}
