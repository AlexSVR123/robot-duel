$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildRaw=$null
try{
    $buildCredential=Import-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\TeamCitySetupToken.xml'
    $buildRaw=$buildCredential.GetNetworkCredential().Password
    $buildHeaders=@{Authorization=('Bearer '+$buildRaw);Accept='application/json'}
    $buildUri='http://127.0.0.1:8111/app/rest/server/globalSettings'
    $buildDeadline=[DateTime]::UtcNow.AddMinutes(10)
    do{
        try{$buildGlobal=Invoke-RestMethod -Uri $buildUri -Headers $buildHeaders -TimeoutSec 10;break}catch{
            if([DateTime]::UtcNow -gt $buildDeadline){throw}
            Start-Sleep -Seconds 5
        }
    }while($true)
    $buildUrl='http://LAPTOP-PJ3JQKN4:8111'
    $buildGlobal.rootUrl=$buildUrl
    $buildGlobal.PSObject.Properties.Remove('encryptionKey')
    Invoke-RestMethod -Method Put -Uri $buildUri -Headers $buildHeaders -ContentType 'application/json' -Body ($buildGlobal|ConvertTo-Json -Depth 8) -TimeoutSec 60|Out-Null
    $buildCheck=Invoke-RestMethod -Uri $buildUri -Headers $buildHeaders
    if($buildCheck.rootUrl.TrimEnd('/') -ne $buildUrl){throw 'TeamCity public URL did not verify.'}
    @{State='Ready';Url=$buildUrl;VerifiedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath D:\Dev\BuildMachine\TeamCityLanUrl.json -Encoding UTF8
}catch{
    $buildMessage=$_.Exception.Message
    if($buildRaw){$buildMessage=$buildMessage.Replace($buildRaw,'[redacted]')}
    @{State='Failed';Detail=$buildMessage}|ConvertTo-Json|Set-Content -LiteralPath D:\Dev\BuildMachine\TeamCityLanUrl.json -Encoding UTF8
}finally{$buildRaw=$null;$buildCredential=$null;$buildHeaders=$null}
