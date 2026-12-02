param(
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$Commit,
    [Parameter(Mandatory=$true)][string]$Branch,
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9]+$')][string]$BuildNumber
)
$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
if($Branch.StartsWith('refs/heads/')){$Branch=$Branch.Substring('refs/heads/'.Length)}
if($Branch -in @('<default>','main')){$Branch='main'}
if($Branch -notmatch '^(main|(feature|codex)/[A-Za-z0-9][A-Za-z0-9._/-]*)$'){throw 'Unsupported light-check branch.'}
if(Test-Path Env:\ROBOTDUEL_RELEASE_TOKEN){Remove-Item Env:\ROBOTDUEL_RELEASE_TOKEN}
$buildWatch=[Diagnostics.Stopwatch]::StartNew()
$buildCheckout='D:\Dev\CI\RobotDuelLightChecks'
$buildOutput=Join-Path 'D:\Builds\RobotDuel\LightChecks' ($BuildNumber+'-'+$Commit)
$env:TEMP='D:\BuildCache\TeamCityLightAgentTemp\checks';$env:TMP=$env:TEMP
$env:GIT_LFS_SKIP_SMUDGE='1'
New-Item -ItemType Directory -Path $env:TEMP,$buildOutput -Force|Out-Null
function Assert-LightExit([string]$Step){if($LASTEXITCODE -ne 0){throw ($Step+' failed with exit code '+$LASTEXITCODE)}}
$buildRepo='https://github.com/AlexSVR123/robot-duel.git'
if(-not(Test-Path -LiteralPath (Join-Path $buildCheckout '.git'))){
    New-Item -ItemType Directory -Path $buildCheckout -Force|Out-Null
    & git init $buildCheckout;Assert-LightExit 'Initialize light checkout'
    & git -C $buildCheckout remote add origin $buildRepo;Assert-LightExit 'Configure repository'
}
& git -C $buildCheckout config remote.origin.url $buildRepo;Assert-LightExit 'Trusted repository URL'
& git -C $buildCheckout lfs install --local --skip-smudge;Assert-LightExit 'Skip asset downloads'
& git -C $buildCheckout fetch $buildRepo ('+refs/heads/'+$Branch+':refs/remotes/origin/'+$Branch);Assert-LightExit 'Fetch branch'
& git -C $buildCheckout merge-base --is-ancestor $Commit ('refs/remotes/origin/'+$Branch);Assert-LightExit 'Verify branch commit'
$buildDirty=@(& git -C $buildCheckout status --porcelain --untracked-files=no)
if($buildDirty.Count){throw 'The isolated light checkout has tracked edits.'}
& git -C $buildCheckout checkout --detach $Commit;Assert-LightExit 'Checkout exact revision'
if((& git -C $buildCheckout rev-parse HEAD).Trim() -ne $Commit){throw 'Unexpected light-check revision.'}
$buildPython='C:\Users\Admin\AppData\Local\Python\pythoncore-3.14-64\python.exe'
& $buildPython (Join-Path $buildCheckout 'Tools\check_repository.py') --tracked-only;Assert-LightExit 'Repository hygiene'
$buildSyntaxErrors=@();$buildScripts=@()
foreach($buildFolder in @('Tools\CI','Tools\Launcher')){$buildScripts+=@(Get-ChildItem -LiteralPath (Join-Path $buildCheckout $buildFolder) -Filter *.ps1 -Recurse)}
foreach($buildScript in $buildScripts){
    $buildTokens=$null;$buildErrors=$null
    [void][Management.Automation.Language.Parser]::ParseFile($buildScript.FullName,[ref]$buildTokens,[ref]$buildErrors)
    if($buildErrors){$buildSyntaxErrors+=@($buildErrors)}
}
if($buildSyntaxErrors.Count){throw ('PowerShell syntax errors: '+($buildSyntaxErrors|Out-String))}
& (Join-Path $buildCheckout 'Tools\Launcher\Build-Launcher.ps1')
$buildTestReport=Join-Path $buildOutput 'LauncherTests.txt'
& $buildPython (Join-Path $buildCheckout 'Tools\Launcher\Source\test_launcher.py') --validation $buildTestReport;Assert-LightExit 'Launcher integration tests'
$buildTestText=[IO.File]::ReadAllText($buildTestReport)
if($buildTestText -notmatch 'LAUNCHER_TESTS_COMPLETE passed=([0-9]+)'){throw 'The launcher tests did not produce their completion marker.'}
$buildCount=[int]$Matches[1]
if($buildCount -lt 1){throw 'No launcher checks passed.'}
@{State='Succeeded';Commit=$Commit;Branch=$Branch;SourceHygiene='Passed';PowerShellFilesParsed=$buildScripts.Count;LauncherTestsPassed=$buildCount;AssetDownloadEnabled=$false;PublicationEnabled=$false;TotalSeconds=[Math]::Round($buildWatch.Elapsed.TotalSeconds,2);FinishedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $buildOutput 'result.json') -Encoding UTF8
Write-Output ('ASUS_LIGHT_CHECK_PASSED '+$Commit+' launcher_tests='+$buildCount)
