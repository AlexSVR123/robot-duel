param([string]$OutputDirectory=(Join-Path $PSScriptRoot 'Windows'))
$ErrorActionPreference='Stop'
$buildCompiler=Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if(-not(Test-Path -LiteralPath $buildCompiler)){throw 'The Windows .NET Framework C# compiler is missing.'}
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$buildExe=Join-Path $OutputDirectory 'RobotDuelLauncher.exe'
& $buildCompiler /nologo /target:winexe /platform:x64 /optimize+ /utf8output "/out:$buildExe" "/win32manifest:$PSScriptRoot\Source\Launcher.manifest" /reference:System.dll /reference:System.Core.dll /reference:System.Drawing.dll /reference:System.Windows.Forms.dll /reference:System.Net.Http.dll /reference:System.Runtime.Serialization.dll /reference:System.IO.Compression.dll /reference:System.IO.Compression.FileSystem.dll (Join-Path $PSScriptRoot 'Source\Launcher.cs') (Join-Path $PSScriptRoot 'Source\Branches.cs')
if($LASTEXITCODE -ne 0){throw 'Launcher compilation failed.'}
$buildToolDir=Join-Path $PSScriptRoot 'ThirdParty\HDiffPatch'
$buildZip=Join-Path $buildToolDir 'hdiffpatch_v5.1.3_bin_windows64.zip'
New-Item -ItemType Directory -Path $buildToolDir -Force | Out-Null
if(-not(Test-Path -LiteralPath $buildZip)){
    Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/sisong/HDiffPatch/releases/download/v5.1.3/hdiffpatch_v5.1.3_bin_windows64.zip' -OutFile $buildZip
}
if((Get-FileHash -LiteralPath $buildZip -Algorithm SHA256).Hash -ne '77f141386e5d8f785c1c846e10fbbc19b6c05aa00e3f59cc44670fb3f0e2ae94'){throw 'HDiffPatch checksum does not match its pinned release.'}
Expand-Archive -LiteralPath $buildZip -DestinationPath $buildToolDir -Force
Copy-Item -LiteralPath (Join-Path $buildToolDir 'windows64\hpatchz.exe') -Destination $OutputDirectory -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'THIRD-PARTY-NOTICES.txt') -Destination $OutputDirectory -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Licenses') -Destination $OutputDirectory -Recurse -Force
Write-Output $buildExe
