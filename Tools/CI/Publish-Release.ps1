param(
    [Parameter(Mandatory=$true)][ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]{0,99}$')][string]$Version,
    [ValidateSet('true','false')][string]$Enabled='false',
    [string]$Branch='main',
    [switch]$Preview
)
$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
if($Enabled -ne 'true'){Write-Output 'Local playable build ready. GitHub publication is disabled until the secure credential is configured.';return}
if(($Branch -cne 'main') -ne [bool]$Preview){throw 'Non-main publications must explicitly use Preview.'}
$buildRaw=$null
if($Preview){
    . (Join-Path $PSScriptRoot 'Preview-Common.ps1')
    $buildChannel=Get-PreviewChannel $Branch
    if(-not $Version.StartsWith(('preview-'+$buildChannel+'-'),[StringComparison]::Ordinal)){throw 'Preview tag does not match branch.'}
    $buildCredential=Import-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\GitHubReleaseToken.xml'
    $buildRaw=$buildCredential.GetNetworkCredential().Password
}else{
    if(-not$env:ROBOTDUEL_RELEASE_TOKEN){throw 'Configure env.ROBOTDUEL_RELEASE_TOKEN as a TeamCity password parameter with Contents: write for robot-duel only.'}
    $buildRaw=$env:ROBOTDUEL_RELEASE_TOKEN
}
try {
$buildRoot=Join-Path 'D:\Builds\RobotDuel\Releases' $Version
$buildMarkerRoot='D:\Builds\RobotDuel'
if($Preview){$buildMarkerRoot=Join-Path 'D:\Builds\RobotDuel\Previews' $buildChannel;$buildRoot=Join-Path (Join-Path $buildMarkerRoot 'Releases') $Version}
$buildManifest=[IO.File]::ReadAllText((Join-Path $buildRoot 'release-manifest.json'))|ConvertFrom-Json
if($buildManifest.version -ne $Version){throw 'Release version mismatch.'}
if(($buildManifest.branch -and $buildManifest.branch -cne $Branch) -or (-not $buildManifest.branch -and $Preview)){throw 'Release branch mismatch.'}
$buildApi='https://api.github.com/repos/AlexSVR123/robot-duel'
$buildHeaders=@{Authorization=('Bearer '+$buildRaw);Accept='application/vnd.github+json';'User-Agent'='RobotDuel-TeamCity';'X-GitHub-Api-Version'='2022-11-28'}
try {
    $buildExisting=Invoke-RestMethod -Uri ($buildApi+'/releases/tags/'+[Uri]::EscapeDataString($Version)) -Headers $buildHeaders
}catch {
    if([int]$_.Exception.Response.StatusCode -ne 404){throw}
    $buildExisting=$null
}
if($buildExisting){throw 'A release with this tag already exists. Inspect it before retrying; published assets must remain immutable.'}
$buildBody='Windows Shipping build from '+$Branch+' commit '+$buildManifest.commit+'. Download RobotDuelLauncher-Windows.zip, select the release branch, then Install. Online players must use the same build.'
if($Preview){$buildBody="<!-- robotduel-branch: $Branch -->`n`nTest build. $buildBody"}
$buildPayload=@{tag_name=$Version;target_commitish=$buildManifest.commit;name=('Robot Duel '+$(if($Preview){$Branch+' test '+$Version}else{$Version}));body=$buildBody;draft=$true;prerelease=[bool]$Preview}|ConvertTo-Json
$buildRelease=Invoke-RestMethod -Method Post -Uri ($buildApi+'/releases') -Headers $buildHeaders -ContentType 'application/json' -Body $buildPayload
$buildUpload=$buildRelease.upload_url -replace '\{.*$',''
$buildAssets=@($buildManifest.full.name,'RobotDuelLauncher-Windows.zip','release-manifest.json')
if($buildManifest.patch){$buildAssets+=@($buildManifest.patch.name)}
foreach($buildAsset in $buildAssets){
    $buildFile=Join-Path $buildRoot $buildAsset
    if((Get-Item -LiteralPath $buildFile).Length -ge 2GB){throw 'GitHub assets must each be under 2 GiB.'}
    $buildUploadWatch=[Diagnostics.Stopwatch]::StartNew()
    Write-Output ('GITHUB_UPLOAD_START '+$buildAsset+' bytes='+(Get-Item -LiteralPath $buildFile).Length)
    Invoke-RestMethod -Method Post -Uri ($buildUpload+'?name='+[Uri]::EscapeDataString($buildAsset)) -Headers $buildHeaders -ContentType 'application/octet-stream' -InFile $buildFile|Out-Null
    Write-Output ('GITHUB_UPLOAD_COMPLETE '+$buildAsset+' seconds='+$buildUploadWatch.Elapsed.TotalSeconds.ToString('F3',[Globalization.CultureInfo]::InvariantCulture))
}
$buildLatest=if($Preview){'false'}else{'true'}
$buildPublished=Invoke-RestMethod -Method Patch -Uri ($buildApi+'/releases/'+$buildRelease.id) -Headers $buildHeaders -ContentType 'application/json' -Body (@{draft=$false;make_latest=$buildLatest}|ConvertTo-Json)
$buildMarker=Join-Path $buildMarkerRoot 'published.json'
$buildMarkerNext=$buildMarker+'.next'
[IO.File]::WriteAllText($buildMarkerNext,(@{Version=$Version;Commit=$buildManifest.commit;ReleaseDirectory=$buildRoot;Url=$buildPublished.html_url}|ConvertTo-Json),[Text.UTF8Encoding]::new($false))
if(Test-Path -LiteralPath $buildMarker){[IO.File]::Replace($buildMarkerNext,$buildMarker,($buildMarker+'.previous'))}else{[IO.File]::Move($buildMarkerNext,$buildMarker)}
Write-Output ('GITHUB_RELEASE_PUBLISHED '+$buildPublished.html_url)
}catch{
    $buildMessage=$_.Exception.Message;if($buildRaw){$buildMessage=$buildMessage.Replace($buildRaw,'[redacted]')};throw $buildMessage
}finally{$buildRaw=$null;$buildCredential=$null;$buildHeaders=$null}
