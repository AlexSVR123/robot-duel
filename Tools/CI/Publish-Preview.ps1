param(
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$Commit,
    [string]$Branch=$env:ROBOTDUEL_PREVIEW_BRANCH,
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9]{1,12}$')][string]$BuildNumber
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Preview-Common.ps1')
$buildVersion=Get-PreviewVersion $Branch $Commit $BuildNumber
$buildReadyPath=Join-Path (Join-Path 'D:\Builds\RobotDuel\Previews' (Get-PreviewChannel $Branch)) 'latest.json'
$buildReady=[IO.File]::ReadAllText($buildReadyPath)|ConvertFrom-Json
if($buildReady.Version -cne $buildVersion -or $buildReady.Commit -cne $Commit -or $buildReady.Branch -cne $Branch){throw 'The matching preview package has not completed.'}
& (Join-Path $PSScriptRoot 'Publish-Release.ps1') -Version $buildVersion -Branch $Branch -Preview -Enabled true
