$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
if(-not([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Install the mutex guard as administrator.'}
$buildSource=Join-Path $PSScriptRoot 'Maintain-BuildMutexAccess.ps1'
if(-not(Test-Path -LiteralPath $buildSource)){throw 'The mutex guard source is missing.'}
$buildHome=Join-Path $env:ProgramData 'RobotDuelBuildHost'
$buildMarker=Join-Path $buildHome 'RobotDuelOwned.json'
if((Test-Path -LiteralPath $buildHome) -and -not(Test-Path -LiteralPath $buildMarker)){throw 'An existing system helper directory needs review.'}
New-Item -ItemType Directory -Path $buildHome -Force|Out-Null
$buildUser=[Security.Principal.WindowsIdentity]::GetCurrent().User
$buildAdmins=[Security.Principal.SecurityIdentifier]::new('S-1-5-32-544')
$buildSystem=[Security.Principal.SecurityIdentifier]::new('S-1-5-18')
$buildAcl=[Security.AccessControl.DirectorySecurity]::new()
$buildAcl.SetOwner($buildAdmins);$buildAcl.SetAccessRuleProtection($true,$false)
$buildInherit=[Security.AccessControl.InheritanceFlags]::ContainerInherit -bor [Security.AccessControl.InheritanceFlags]::ObjectInherit
foreach($buildPrincipal in @($buildAdmins,$buildSystem)){$buildAcl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new($buildPrincipal,[Security.AccessControl.FileSystemRights]::FullControl,$buildInherit,[Security.AccessControl.PropagationFlags]::None,[Security.AccessControl.AccessControlType]::Allow))}
$buildAcl.AddAccessRule([Security.AccessControl.FileSystemAccessRule]::new($buildUser,[Security.AccessControl.FileSystemRights]::ReadAndExecute,$buildInherit,[Security.AccessControl.PropagationFlags]::None,[Security.AccessControl.AccessControlType]::Allow))
Set-Acl -LiteralPath $buildHome -AclObject $buildAcl
$buildTarget=Join-Path $buildHome 'Maintain-BuildMutexAccess.ps1'
Copy-Item -LiteralPath $buildSource -Destination $buildTarget -Force
@{Owner='RobotDuel build host';Schema=1}|ConvertTo-Json|Set-Content -LiteralPath $buildMarker -Encoding UTF8
foreach($buildFile in @($buildTarget,$buildMarker)){$buildFileAcl=Get-Acl -LiteralPath $buildFile;$buildFileAcl.SetOwner($buildAdmins);Set-Acl -LiteralPath $buildFile -AclObject $buildFileAcl}
$buildAction=New-ScheduledTaskAction -Execute 'powershell.exe' -Argument ('-NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File "'+$buildTarget+'"')
$buildUserName=$env:COMPUTERNAME+'\'+$env:USERNAME
$buildPrincipal=New-ScheduledTaskPrincipal -UserId $buildUserName -LogonType Interactive -RunLevel Highest
$buildTrigger=New-ScheduledTaskTrigger -AtLogOn -User $buildUserName
$buildSettings=New-ScheduledTaskSettingsSet -ExecutionTimeLimit ([TimeSpan]::Zero) -StartWhenAvailable -Priority 7
Register-ScheduledTask -TaskPath '\RobotDuelBuilds\' -TaskName RobotDuel-BuildMutexGuard -Action $buildAction -Trigger $buildTrigger -Principal $buildPrincipal -Settings $buildSettings -Force|Out-Null
Start-ScheduledTask -TaskPath '\RobotDuelBuilds\' -TaskName RobotDuel-BuildMutexGuard
Write-Output 'BUILD_MUTEX_GUARD_INSTALLED'
