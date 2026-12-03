param(
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$Commit,
    [Parameter(Mandatory=$true)][ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._/-]*$')][string]$Branch,
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9]+$')][string]$BuildNumber
)
$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildMutex=New-Object Threading.Mutex($false,'Global\RobotDuelBranchCheck');$buildOwned=$false
try{
    try{$buildOwned=$buildMutex.WaitOne([TimeSpan]::FromHours(8))}catch [Threading.AbandonedMutexException]{$buildOwned=$true}
    if(-not$buildOwned){throw 'The ASUS heavy-work queue timed out.'}
    $buildMemoryDeadline=[DateTime]::UtcNow.AddHours(3)
    while((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory -lt 12GB/1KB){
        if([DateTime]::UtcNow -gt $buildMemoryDeadline){throw 'Insufficient free RAM for the Editor check.'}
        Write-Output 'Waiting for at least 12 GiB free RAM before the Editor build.'
        Start-Sleep -Seconds 15
    }
    $buildElapsed=[Diagnostics.Stopwatch]::StartNew()
    if([Diagnostics.Process]::GetCurrentProcess().SessionId -eq 0){throw 'Run the agent in its signed-in ASUS desktop session.'}
    if(Test-Path Env:\ROBOTDUEL_RELEASE_TOKEN){Remove-Item Env:\ROBOTDUEL_RELEASE_TOKEN}
    $env:UE_ROOT='D:\Unreal\UE_5.8';$env:TEMP='D:\BuildCache\Temp';$env:TMP=$env:TEMP
    [Environment]::SetEnvironmentVariable('UE-LocalDataCachePath','D:\BuildCache\UnrealDDC','Process')
    [Environment]::SetEnvironmentVariable('UE-ZenDataPath','D:\BuildCache\Zen','Process')
    $env:GIT_LFS_SKIP_SMUDGE='1'
    $buildCheckout='D:\Dev\CI\RobotDuelChecks'
    $buildRepo='https://github.com/AlexSVR123/robot-duel.git'
    function Assert-CheckExit([string]$Step){if($LASTEXITCODE -ne 0){throw ($Step+' failed with exit code '+$LASTEXITCODE)}}
    & git check-ref-format --branch $Branch;Assert-CheckExit 'Branch name'
    if(-not(Test-Path -LiteralPath (Join-Path $buildCheckout '.git'))){
        New-Item -ItemType Directory -Path $buildCheckout -Force|Out-Null
        & git init $buildCheckout;Assert-CheckExit 'Initialize isolated checkout'
        & git -C $buildCheckout remote add origin $buildRepo;Assert-CheckExit 'Configure repository'
    }
    & git -C $buildCheckout config remote.origin.url $buildRepo;Assert-CheckExit 'Trusted repository URL'
    & git -C $buildCheckout lfs install --local;Assert-CheckExit 'LFS configuration'
    & git -C $buildCheckout config lfs.storage D:/BuildCache/GitLFS/robot-duel;Assert-CheckExit 'Shared LFS cache'
    & git -C $buildCheckout fetch $buildRepo ('+refs/heads/'+$Branch+':refs/remotes/origin/'+$Branch);Assert-CheckExit 'Fetch trusted repository branch'
    & git -C $buildCheckout merge-base --is-ancestor $Commit ('refs/remotes/origin/'+$Branch);Assert-CheckExit 'Branch commit verification'
    $buildDirty=@(& git -C $buildCheckout status --porcelain --untracked-files=no)
    if($buildDirty.Count){throw 'The isolated check checkout has tracked edits.'}
    & git -C $buildCheckout checkout --detach $Commit;Assert-CheckExit 'Exact checkout'
    & git -C $buildCheckout lfs pull origin;Assert-CheckExit 'LFS checkout'
    if((& git -C $buildCheckout rev-parse HEAD).Trim() -ne $Commit){throw 'The checkout does not match the requested revision.'}
    $buildCompileElapsed=[Diagnostics.Stopwatch]::StartNew()
    $buildFreeBeforeEditor=[Math]::Round((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB,2)
    & (Join-Path $buildCheckout 'Tools\Build.ps1') -Target RobotDuelEditor -Configuration Development -MaxParallelActions 4
    $buildCompileElapsed.Stop()
    # Editor builds include development-only review hooks. Compile the actual
    # Shipping target too, so a guarded field used by runtime code cannot pass
    # the required PR check and then break the main release. No cook or publish.
    $buildShippingElapsed=[Diagnostics.Stopwatch]::StartNew()
    & (Join-Path $buildCheckout 'Tools\Build.ps1') -Target RobotDuel -Configuration Shipping -MaxParallelActions 4
    $buildShippingElapsed.Stop()
    $buildOutput=Join-Path D:\Builds\RobotDuel\Checks ($BuildNumber+'-'+$Commit)
    New-Item -ItemType Directory -Path $buildOutput -Force|Out-Null
    $buildLog=Join-Path $buildOutput 'Automation.log'
    $buildReport=Join-Path $buildOutput 'Report'
    $buildArguments=@(('"{0}"' -f (Join-Path $buildCheckout 'RobotDuel.uproject')),'-unattended','-nop4','-nosplash','-nosound','-NullRHI','-NoLiveCoding','-stdout','-FullStdOutLogOutput',('-abslog="'+$buildLog+'"'),('-ReportExportPath="'+$buildReport+'"'),'-TestExit="Automation Test Queue Empty"','-ExecCmds="Automation RunTests RobotDuel;Quit"')
    $buildTests=Start-Process -FilePath (Join-Path $env:UE_ROOT 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe') -WorkingDirectory $buildCheckout -ArgumentList $buildArguments -WindowStyle Hidden -PassThru
    if(-not$buildTests.WaitForExit(1800000)){Stop-Process -Id $buildTests.Id;throw 'Automation tests exceeded 30 minutes.'}
    if($buildTests.ExitCode -ne 0){throw ('Automation tests exited with code '+$buildTests.ExitCode)}
    $buildIndex=Join-Path $buildReport 'index.json'
    if(-not(Test-Path -LiteralPath $buildIndex)){throw 'Automation did not produce its JSON report.'}
    $buildResults=[IO.File]::ReadAllText($buildIndex)|ConvertFrom-Json
    $buildPassed=[int]$buildResults.succeeded+[int]$buildResults.succeededWithWarnings
    if($buildResults.failed -gt 0 -or $buildResults.notRun -gt 0 -or $buildResults.inProcess -gt 0 -or $buildPassed -lt 1){throw 'Automation has failures, incomplete tests, or no successful tests.'}
    $buildProof=[ordered]@{State='Succeeded';BuildNumber=$BuildNumber;Commit=$Commit;Branch=$Branch;Succeeded=$buildPassed;Failed=$buildResults.failed;EditorCompilerActions=4;EditorMinimumFreeGiB=12;FreeGiBBeforeEditor=$buildFreeBeforeEditor;EditorBuildSeconds=[Math]::Round($buildCompileElapsed.Elapsed.TotalSeconds,2);ShippingBuild='Succeeded';ShippingBuildSeconds=[Math]::Round($buildShippingElapsed.Elapsed.TotalSeconds,2);TotalSeconds=[Math]::Round($buildElapsed.Elapsed.TotalSeconds,2);Report=$buildIndex;PublicationEnabled=$false;FinishedUtc=[DateTime]::UtcNow.ToString('o')}
    $buildProof|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $buildOutput 'result.json') -Encoding UTF8
    Write-Output ('ASUS_BRANCH_CHECK_PASSED '+$Branch+' '+$Commit+' tests='+$buildPassed)
}finally{if($buildOwned){$buildMutex.ReleaseMutex()};$buildMutex.Dispose()}
