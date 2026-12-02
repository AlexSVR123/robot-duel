$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
if($env:COMPUTERNAME -ne 'LAPTOP-PJ3JQKN4'){throw 'Run this locally on the ASUS.'}
$buildSecretRoot='D:\Dev\BuildMachine\Secrets'
if(-not(Test-Path -LiteralPath $buildSecretRoot)){throw 'The protected setup directory is missing.'}
$buildCredential=Get-Credential -Message 'Enter the TeamCity administrator account you just created (not your Windows login).'
if(-not$buildCredential){throw 'TeamCity sign-in was cancelled.'}
try {
    $buildBasic=[Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes(($buildCredential.UserName+':'+$buildCredential.GetNetworkCredential().Password)))
    $buildHeaders=@{Authorization=('Basic '+$buildBasic);Accept='application/json'}
    $buildBase='http://127.0.0.1:8111/httpAuth/app/rest'
    $buildUser=Invoke-RestMethod -Uri ($buildBase+'/users/current') -Headers $buildHeaders
    $buildTokenName='RobotDuel-Setup-'+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')
    $buildExpiry=[DateTime]::UtcNow.AddDays(1).ToString("yyyyMMdd'T'HHmmss'+0000'")
    $buildToken=Invoke-RestMethod -Method Post -Uri ($buildBase+'/users/current/tokens/'+$buildTokenName) -Headers $buildHeaders -ContentType 'application/json' -Body (@{name=$buildTokenName;expirationTime=$buildExpiry}|ConvertTo-Json)
    if(-not$buildToken.value){throw 'TeamCity did not return an API token.'}
    $buildProtected=New-Object Management.Automation.PSCredential('TeamCitySetup',(ConvertTo-SecureString $buildToken.value -AsPlainText -Force))
    $buildProtected|Export-Clixml -LiteralPath (Join-Path $buildSecretRoot 'TeamCitySetupToken.xml')
    [ordered]@{State='Ready';TokenName=$buildTokenName;UserId=$buildUser.id;RequestedExpirationUtc=$buildExpiry;ProtectedWithWindowsDPAPI=$true;CreatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath 'D:\Dev\BuildMachine\TeamCityAutomationReady.json' -Encoding UTF8
    Write-Host 'TeamCity setup authorization saved securely on ASUS. No password or token was printed.' -ForegroundColor Green
} finally {
    $buildBasic=$null;$buildHeaders=$null;$buildToken=$null;$buildCredential=$null;$buildProtected=$null
}
