$ErrorActionPreference='Stop'
$buildLatest=[IO.File]::ReadAllText('D:\Builds\RobotDuel\latest.json')|ConvertFrom-Json
$buildExecutable=[IO.Path]::GetFullPath([string]$buildLatest.Executable)
if(-not$buildExecutable.StartsWith('D:\Builds\RobotDuel\Releases\',[StringComparison]::OrdinalIgnoreCase)){throw 'Unexpected game path.'}
if(-not(Test-Path -LiteralPath $buildExecutable)){throw 'No verified playable build is available yet.'}
Start-Process -FilePath $buildExecutable -WorkingDirectory (Split-Path $buildExecutable -Parent)
