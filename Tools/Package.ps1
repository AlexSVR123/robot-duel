param([string]$OutputDirectory)
. "$PSScriptRoot\UnrealEnvironment.ps1"
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $ProjectRoot 'Releases\Windows' }
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
& "$PSScriptRoot\Build.ps1"
& "$PSScriptRoot\PrepareAssets.ps1"
& $RunUAT BuildCookRun "-project=$ProjectFile" -noP4 -platform=Win64 -clientconfig=Shipping -build -cook -stage -pak -iostore -archive "-archivedirectory=$OutputDirectory" -unattended -utf8output -nocompileeditor -nodebuginfo
if ($LASTEXITCODE -ne 0) { throw "Packaging failed with exit code $LASTEXITCODE" }
Write-Host "Packaged game: $OutputDirectory"
