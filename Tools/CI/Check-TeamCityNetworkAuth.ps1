$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildRaw=$null
try{
    $buildCredential=Import-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\TeamCitySetupToken.xml'
    $buildRaw=$buildCredential.GetNetworkCredential().Password
    $buildAuth=Invoke-RestMethod -Uri 'http://127.0.0.1:8111/app/rest/server/authSettings' -Headers @{Authorization=('Bearer '+$buildRaw);Accept='application/json'}
    if($buildAuth.allowGuest){throw 'Guest access must be disabled before enabling LAN access.'}
    @{State='Verified';GuestAccessEnabled=[bool]$buildAuth.allowGuest;VerifiedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath D:\Dev\BuildMachine\TeamCityNetworkAuth.json -Encoding UTF8
}catch{
    $buildMessage=$_.Exception.Message
    if($buildRaw){$buildMessage=$buildMessage.Replace($buildRaw,'[redacted]')}
    @{State='Failed';Detail=$buildMessage}|ConvertTo-Json|Set-Content -LiteralPath D:\Dev\BuildMachine\TeamCityNetworkAuth.json -Encoding UTF8
}finally{$buildRaw=$null;$buildCredential=$null}
