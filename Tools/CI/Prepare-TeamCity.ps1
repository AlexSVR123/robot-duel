$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildInstallers='D:\Dev\BuildMachine\Installers'
$buildTeamCity='D:\DevTools\TeamCity'
$buildJavaRoot='D:\DevTools\TeamCityJava21'
New-Item -ItemType Directory -Path $buildInstallers,$buildJavaRoot,'D:\Dev\BuildMachine\TeamCityData','D:\BuildCache\TeamCityTemp' -Force|Out-Null
function Get-BuildDownload([string]$Url,[string]$Path,[string]$Hash){
    if(-not(Test-Path -LiteralPath $Path) -or (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $Hash){
        & curl.exe -fsSL --retry 2 -o $Path $Url
        if($LASTEXITCODE -ne 0){throw 'A TeamCity prerequisite download failed.'}
    }
    if((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $Hash){throw 'A TeamCity prerequisite checksum failed.'}
}
$buildJavaMeta=@(Invoke-RestMethod -Uri 'https://api.adoptium.net/v3/assets/latest/21/hotspot?architecture=x64&heap_size=normal&image_type=jre&jvm_impl=hotspot&os=windows&vendor=eclipse')[0].binary.package
$buildJavaZip=Join-Path $buildInstallers $buildJavaMeta.name
Get-BuildDownload $buildJavaMeta.link $buildJavaZip $buildJavaMeta.checksum
if(-not@(Get-ChildItem -LiteralPath $buildJavaRoot -Directory).Count){Expand-Archive -LiteralPath $buildJavaZip -DestinationPath $buildJavaRoot}
$buildJava=@(Get-ChildItem -LiteralPath $buildJavaRoot -Directory|Where-Object{Test-Path -LiteralPath (Join-Path $_.FullName 'bin\java.exe')})
if($buildJava.Count -ne 1){throw 'Could not identify the dedicated TeamCity Java 21 runtime.'}
$buildUrl='https://download.jetbrains.com/teamcity/TeamCity-2026.2.2.tar.gz'
$buildChecksumText=(Invoke-WebRequest -UseBasicParsing -Uri ($buildUrl+'.sha256')).Content
$buildChecksum=[regex]::Match($buildChecksumText,'[a-fA-F0-9]{64}').Value
if(-not$buildChecksum){throw 'JetBrains did not return a valid archive checksum.'}
$buildArchive=Join-Path $buildInstallers 'TeamCity-2026.2.2.tar.gz'
Get-BuildDownload $buildUrl $buildArchive $buildChecksum
if(Test-Path -LiteralPath $buildTeamCity){throw 'TeamCity directory already exists; inspect it before preparing another installation.'}
& tar.exe -xf $buildArchive -C D:/DevTools
if($LASTEXITCODE -ne 0){throw 'TeamCity extraction failed.'}
$buildServerXml=Join-Path $buildTeamCity 'conf\server.xml'
[xml]$buildServer=[IO.File]::ReadAllText($buildServerXml)
$buildConnectors=@($buildServer.Server.Service.Connector|Where-Object{[string]$_.port -eq '8111'})
if($buildConnectors.Count -ne 1){throw 'Could not identify the TeamCity HTTP listener.'}
$buildConnectors[0].SetAttribute('address','127.0.0.1')
$buildServer.Save($buildServerXml)
[ordered]@{Home=$buildTeamCity;JavaHome=$buildJava[0].FullName;Data='D:\Dev\BuildMachine\TeamCityData';Version='2026.2.2';ArchiveSHA256=$buildChecksum;JavaArchiveSHA256=$buildJavaMeta.checksum}|ConvertTo-Json|Set-Content -LiteralPath 'D:\Dev\BuildMachine\TeamCityRuntime.json' -Encoding UTF8
Write-Output 'TEAMCITY_FILES_VERIFIED_AND_PREPARED'
