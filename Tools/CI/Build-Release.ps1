param(
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$Commit,
    [Parameter(Mandatory=$true)][ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]{0,99}$')][string]$Version,
    [string]$Branch='main',
    [switch]$Preview,
    [string]$DistributionRoot,
    [ValidateRange(1,50)][int]$KeepReleases=3
)
$ErrorActionPreference='Stop'
$ProgressPreference='SilentlyContinue'
if(($Branch -cne 'main') -ne [bool]$Preview){throw 'Non-main releases must explicitly use Preview.'}
if($Preview){
    . (Join-Path $PSScriptRoot 'Preview-Common.ps1')
    $buildChannel=Get-PreviewChannel $Branch
    if(-not $Version.StartsWith(('preview-'+$buildChannel+'-'),[StringComparison]::Ordinal)){throw 'Preview tag does not match branch.'}
    if(-not $DistributionRoot){throw 'Preview builds require trusted distribution tools outside the source checkout.'}
    # Branch build scripts must never inherit the publication credential.
    Remove-Item Env:ROBOTDUEL_RELEASE_TOKEN -ErrorAction SilentlyContinue
}
$buildMutex=New-Object Threading.Mutex($false,'Global\BuildboxHeavyWork')
$buildOwned=$false
$buildTotalTime=[Diagnostics.Stopwatch]::StartNew()
function Write-BuildTiming([string]$Name,[Diagnostics.Stopwatch]$Timer) {
    $buildSeconds=$Timer.Elapsed.TotalSeconds.ToString('F3',[Globalization.CultureInfo]::InvariantCulture)
    Write-Output ("##teamcity[buildStatisticValue key='robotduel."+$Name+".seconds' value='"+$buildSeconds+"']")
    Write-Output ('BUILD_STAGE_TIME '+$Name+' '+$buildSeconds+'s')
    $Timer.Restart()
}
function Assert-BuildExit([string]$Step) { if($LASTEXITCODE -ne 0){throw "$Step failed with exit code $LASTEXITCODE"} }
function Write-BuildJson([string]$Path,$Value) {
    $buildTemp=$Path+'.next'
    [IO.File]::WriteAllText($buildTemp,($Value|ConvertTo-Json -Depth 8),[Text.UTF8Encoding]::new($false))
    if(Test-Path -LiteralPath $Path){[IO.File]::Replace($buildTemp,$Path,($Path+'.previous'))}else{[IO.File]::Move($buildTemp,$Path)}
}
# Retention. Each main build adds about 6 GB to D: (the game folder and zip under Releases, and the package under
# Staging), and on 2026-12-04 the drive filled after 53 builds. Every published release is also on GitHub, so ASUS keeps
# only what it still needs. Removal problems are logged and never fail the build.
function Test-BuildUnder([string]$Path,[string]$Root) {
    return $Path.StartsWith(($Root.TrimEnd('\')+'\'),[StringComparison]::OrdinalIgnoreCase)
}
function Remove-BuildFolder([string]$Path,[string]$What) {
    try{
        if((Get-Item -LiteralPath $Path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){Write-Output ('BUILD_RETENTION kept '+$What+' '+$Path+': it is a link');return}
        Remove-Item -LiteralPath $Path -Recurse -Force
        Write-Output ('BUILD_RETENTION removed '+$What+' '+(Split-Path $Path -Leaf))
    }catch{Write-Output ('BUILD_RETENTION could not remove '+$What+' '+$Path+': '+$_.Exception.Message)}
}
# Staging holds one build's package until prepare_release.py has copied it into the release. Builds that use it hold
# the heavy-work slot, so once this build holds the slot every folder in it is left over from an earlier build.
function Clear-BuildStaging([string]$Root) {
    try{
        if(-not(Test-BuildUnder $Root 'D:\Builds\RobotDuel') -or -not(Test-Path -LiteralPath $Root)){return}
        foreach($buildOld in @(Get-ChildItem -LiteralPath $Root -Directory -Force)){Remove-BuildFolder $buildOld.FullName 'staging'}
    }catch{Write-Output ('BUILD_RETENTION skipped staging: '+$_.Exception.Message)}
}
# Keeps, under one release root: the release being built; the folders that published.json (the next build's patch
# baseline) and latest.json (the playable ASUS build) name; versions listed in keep.txt beside them, one per line, for
# a package a measurement still uses; any release a running process was started from; and the newest $Keep releases
# that have a release-manifest.json. Everything else under the root is removed, unfinished folders included.
function Remove-OldReleases([string]$Root,[string]$MarkerRoot,[string]$Current,[int]$Keep) {
    try{Remove-OldReleasesIn $Root $MarkerRoot $Current $Keep}catch{Write-Output ('BUILD_RETENTION skipped releases: '+$_.Exception.Message)}
}
function Remove-OldReleasesIn([string]$Root,[string]$MarkerRoot,[string]$Current,[int]$Keep) {
    if(-not(Test-BuildUnder $Root 'D:\Builds\RobotDuel') -or -not(Test-Path -LiteralPath $Root)){return}
    $buildRoot=[IO.Path]::GetFullPath($Root).TrimEnd('\')
    $buildKeep=New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    [void]$buildKeep.Add([IO.Path]::GetFullPath($Current).TrimEnd('\'))
    foreach($buildMarkerName in @('published.json','latest.json')){
        $buildMarkerPath=Join-Path $MarkerRoot $buildMarkerName
        if(-not(Test-Path -LiteralPath $buildMarkerPath)){continue}
        # A marker that cannot be read keeps everything: a wrong guess here would delete the patch baseline.
        try{$buildMarkerDir=[string]([IO.File]::ReadAllText($buildMarkerPath)|ConvertFrom-Json).ReleaseDirectory}
        catch{Write-Output ('BUILD_RETENTION skipped: cannot read '+$buildMarkerPath);return}
        if(-not$buildMarkerDir){Write-Output ('BUILD_RETENTION skipped: no ReleaseDirectory in '+$buildMarkerPath);return}
        [void]$buildKeep.Add([IO.Path]::GetFullPath($buildMarkerDir).TrimEnd('\'))
    }
    $buildPins=Join-Path $MarkerRoot 'keep.txt'
    if(Test-Path -LiteralPath $buildPins){
        foreach($buildLine in [IO.File]::ReadAllLines($buildPins)){
            $buildPin=$buildLine.Trim()
            if($buildPin -and -not$buildPin.StartsWith('#')){[void]$buildKeep.Add((Join-Path $buildRoot $buildPin).TrimEnd('\'))}
        }
    }
    $buildAll=@(Get-ChildItem -LiteralPath $buildRoot -Directory -Force)
    $buildFinished=@($buildAll|Where-Object{Test-Path -LiteralPath (Join-Path $_.FullName 'release-manifest.json')}|Sort-Object CreationTimeUtc -Descending)
    foreach($buildRecent in @($buildFinished|Select-Object -First $Keep)){[void]$buildKeep.Add($buildRecent.FullName.TrimEnd('\'))}
    $buildRunning=@(Get-Process|ForEach-Object{try{$_.Path}catch{$null}}|Where-Object{$_})
    foreach($buildOld in $buildAll){
        $buildPath=$buildOld.FullName.TrimEnd('\')
        if($buildKeep.Contains($buildPath)){continue}
        if(@($buildRunning|Where-Object{Test-BuildUnder $_ $buildPath}).Count){Write-Output ('BUILD_RETENTION kept '+$buildOld.Name+': a running process was started from it');continue}
        Remove-BuildFolder $buildPath 'release'
    }
}
try {
    $buildStageTime=[Diagnostics.Stopwatch]::StartNew()
    Write-Output 'Waiting for the shared ASUS heavy-work slot...'
    try{$buildOwned=$buildMutex.WaitOne([TimeSpan]::FromHours(8))}catch [Threading.AbandonedMutexException]{$buildOwned=$true}
    if(-not$buildOwned){throw 'ASUS build queue timed out.'}
    Write-BuildTiming 'QueueWait' $buildStageTime
    if(-not(Test-Path -LiteralPath 'D:\Dev\BuildMachine\EngineReady.json')){throw 'The Unreal installation has not been verified.'}
    if([Diagnostics.Process]::GetCurrentProcess().SessionId -eq 0){throw 'Run the TeamCity agent in the signed-in desktop session; generated effects require the GPU.'}
    $env:UE_ROOT='D:\Unreal\UE_5.8'
    $env:TEMP='D:\BuildCache\Temp';$env:TMP=$env:TEMP
    [Environment]::SetEnvironmentVariable('UE-LocalDataCachePath','D:\BuildCache\UnrealDDC','Process')
    [Environment]::SetEnvironmentVariable('UE-ZenDataPath','D:\BuildCache\Zen','Process')
    $env:GIT_LFS_SKIP_SMUDGE='1'
    $buildCheckout='D:\Dev\CI\RobotDuel'
    $buildReleaseRoot='D:\Builds\RobotDuel\Releases'
    $buildMarkerRoot='D:\Builds\RobotDuel'
    if($Preview){
        $buildCheckout='D:\Dev\CI\RobotDuelPreview'
        $buildMarkerRoot=Join-Path 'D:\Builds\RobotDuel\Previews' $buildChannel
        $buildReleaseRoot=Join-Path $buildMarkerRoot 'Releases'
    }
    $buildRelease=Join-Path $buildReleaseRoot $Version
    if(Test-Path -LiteralPath $buildRelease){throw 'Release output already exists; use a new build number.'}
    $buildStagingRoot='D:\Builds\RobotDuel\Staging'
    # Make room before building, so a full drive left by an earlier build does not fail this one.
    Clear-BuildStaging $buildStagingRoot
    Remove-OldReleases $buildReleaseRoot $buildMarkerRoot $buildRelease $KeepReleases
    Write-BuildTiming 'Retention' $buildStageTime
    New-Item -ItemType Directory -Path 'D:\Dev\CI',$buildReleaseRoot -Force|Out-Null
    if(-not(Test-Path -LiteralPath (Join-Path $buildCheckout '.git'))){
        & git clone --single-branch --branch $Branch https://github.com/AlexSVR123/robot-duel.git $buildCheckout
        Assert-BuildExit 'Clone'
    }
    & git -C $buildCheckout fetch origin ('+refs/heads/'+$Branch+':refs/remotes/origin/'+$Branch)
    Assert-BuildExit 'Fetch source branch'
    & git -C $buildCheckout merge-base --is-ancestor $Commit ('refs/remotes/origin/'+$Branch)
    Assert-BuildExit 'Trusted source commit check'
    & git -C $buildCheckout lfs install --local
    Assert-BuildExit 'Git LFS configuration'
    & git -C $buildCheckout config --local lfs.storage D:/BuildCache/GitLFS/robot-duel
    Assert-BuildExit 'Shared Git LFS cache'
    # A cancelled build can leave its network version stamp behind (see BuildCookRun below); nothing else is undone.
    $buildStampLeft=@(& git -C $buildCheckout diff --numstat -- Config/DefaultGame.ini)
    if($buildStampLeft.Count -eq 1 -and $buildStampLeft[0] -match '^1\s+1\s' -and @(& git -C $buildCheckout diff -U0 -- Config/DefaultGame.ini|Where-Object{$_ -match '^\+ProjectVersion=.+-[0-9a-f]{7}$'}).Count){
        & git -C $buildCheckout checkout -- Config/DefaultGame.ini
        Assert-BuildExit 'Restore the network version stamp'
    }
    $buildDirty=@(& git -C $buildCheckout status --porcelain --untracked-files=no)
    if($buildDirty.Count){throw 'The isolated CI checkout has tracked edits; inspect them before rebuilding.'}
    & git -C $buildCheckout checkout --detach $Commit
    Assert-BuildExit 'Checkout exact commit'
    & git -C $buildCheckout lfs pull
    Assert-BuildExit 'Git LFS checkout'
    $buildActual=(& git -C $buildCheckout rev-parse HEAD).Trim()
    if($buildActual -ne $Commit){throw 'Checked-out commit does not match TeamCity revision.'}
    Write-BuildTiming 'Checkout' $buildStageTime
    $buildProject=Join-Path $buildCheckout 'RobotDuel.uproject'
    & (Join-Path $buildCheckout 'Tools\Build.ps1') -Target RobotDuelEditor -Configuration Development -MaxParallelActions 4
    Write-BuildTiming 'Editor' $buildStageTime
    & (Join-Path $buildCheckout 'Tools\PrepareAssets.ps1')
    Write-BuildTiming 'PrepareAssets' $buildStageTime
    # The test command must be merged with the game changes before enabling this pipeline.
    $buildSmokeLog=Join-Path $buildCheckout 'Saved\Logs\CI-CityPhysics.log'
    New-Item -ItemType Directory -Path (Split-Path $buildSmokeLog -Parent) -Force|Out-Null
    $buildSmokeArgs=@(('"{0}"' -f $buildProject),'/Game/Maps/Arena','-game','-Multiprocess','-RenderOffscreen','-windowed','-ResX=1280','-ResY=720','-unattended','-nosound','-nosteam','-NoLiveCoding',('-abslog="{0}"' -f $buildSmokeLog),'-ExecCmds="rd.CityPhysics quit"')
    $buildSmoke=Start-Process -FilePath (Join-Path $env:UE_ROOT 'Engine\Binaries\Win64\UnrealEditor.exe') -ArgumentList $buildSmokeArgs -WorkingDirectory $buildCheckout -WindowStyle Hidden -PassThru
    if(-not$buildSmoke.WaitForExit(1800000)){Stop-Process -Id $buildSmoke.Id;throw 'City physics test timed out.'}
    if($buildSmoke.ExitCode -ne 0 -or ([IO.File]::ReadAllText($buildSmokeLog) -notmatch 'CITY_PHYSICS_COMPLETE passed=9 failed=0')){throw 'City physics test failed; release was not created.'}
    Write-BuildTiming 'CityTests' $buildStageTime
    $buildPackage=Join-Path $buildStagingRoot $Version
    # Guests on another build must be told to update instead of joining it. The engine's network version and the Steam
    # build id both come from ProjectVersion, so each package carries its commit there (docs/ONLINE.md).
    $buildGameIni=Join-Path $buildCheckout 'Config\DefaultGame.ini'
    $buildIniText=[IO.File]::ReadAllText($buildGameIni)
    $buildVersionLine=[regex]::Match($buildIniText,'(?m)^ProjectVersion=([^\r\n]+)')
    if(-not$buildVersionLine.Success){throw 'Config/DefaultGame.ini has no ProjectVersion to stamp.'}
    $buildNetVersion=$buildVersionLine.Groups[1].Value.Trim()+'-'+$Commit.Substring(0,7).ToLowerInvariant()
    [IO.File]::WriteAllText($buildGameIni,$buildIniText.Remove($buildVersionLine.Groups[1].Index,$buildVersionLine.Groups[1].Length).Insert($buildVersionLine.Groups[1].Index,$buildNetVersion),[Text.UTF8Encoding]::new($false))
    Write-Output "NETWORK_VERSION $buildNetVersion"
    try{
        & (Join-Path $env:UE_ROOT 'Engine\Build\BatchFiles\RunUAT.bat') BuildCookRun "-project=$buildProject" -noP4 -platform=Win64 -clientconfig=Shipping -build -cook -stage -pak -iostore -prereqs -archive "-archivedirectory=$buildPackage" -unattended -utf8output -nocompileeditor -nodebuginfo '-ubtargs=-MaxParallelActions=4 -WaitMutex'
        Assert-BuildExit 'Shipping package'
    }finally{
        & git -C $buildCheckout checkout -- Config/DefaultGame.ini
    }
    if($LASTEXITCODE -ne 0){throw 'Restoring Config/DefaultGame.ini after the network version stamp failed.'}
    Write-BuildTiming 'BuildCookRun' $buildStageTime
    $buildLauncher=Join-Path $buildCheckout 'Tools\Launcher'
    if($DistributionRoot){$buildLauncher=Join-Path $DistributionRoot 'Tools\Launcher'}
    & (Join-Path $buildLauncher 'Build-Launcher.ps1')
    Write-BuildTiming 'Launcher' $buildStageTime
    $buildPython='C:\Users\Admin\AppData\Local\Python\pythoncore-3.14-64\python.exe'
    $buildPrepareArgs=@((Join-Path $buildLauncher 'Source\prepare_release.py'),'--game',(Join-Path $buildPackage 'Windows'),'--output',$buildRelease,'--version',$Version,'--commit',$Commit,'--branch',$Branch,'--tools',(Join-Path $buildLauncher 'ThirdParty\HDiffPatch\windows64'))
    $buildPublishedFile=Join-Path $buildMarkerRoot 'published.json'
    if(Test-Path -LiteralPath $buildPublishedFile){
        $buildPublished=[IO.File]::ReadAllText($buildPublishedFile)|ConvertFrom-Json
        $buildPrevious=[IO.Path]::GetFullPath([string]$buildPublished.ReleaseDirectory)
        if(-not$buildPrevious.StartsWith(($buildReleaseRoot+'\'),[StringComparison]::OrdinalIgnoreCase)){throw 'Unexpected published baseline directory.'}
        $buildPrepareArgs+=@('--previous',$buildPrevious)
    }
    & $buildPython @buildPrepareArgs
    Assert-BuildExit 'Release and patch verification'
    Write-BuildTiming 'ReleaseAssets' $buildStageTime
    Compress-Archive -Path (Join-Path $buildLauncher 'Windows\RobotDuelLauncher.exe'),(Join-Path $buildLauncher 'Windows\hpatchz.exe'),(Join-Path $buildLauncher 'Windows\THIRD-PARTY-NOTICES.txt'),(Join-Path $buildLauncher 'Windows\Licenses') -DestinationPath (Join-Path $buildRelease 'RobotDuelLauncher-Windows.zip')
    Write-BuildJson (Join-Path $buildMarkerRoot 'latest.json') ([ordered]@{Version=$Version;Commit=$Commit;Branch=$Branch;ReleaseDirectory=$buildRelease;Executable=(Join-Path $buildRelease 'game\RobotDuel.exe');BuiltUtc=[DateTime]::UtcNow.ToString('o')})
    Write-Output "ASUS_PLAYABLE_BUILD_READY $Version $Commit"
    # The release now holds its own copy of the game; Publish-Release.ps1 reads only the release folder.
    Remove-BuildFolder $buildPackage 'staging'
    Remove-OldReleases $buildReleaseRoot $buildMarkerRoot $buildRelease $KeepReleases
    Write-BuildTiming 'Finalize' $buildStageTime
} finally {
    Write-BuildTiming 'BuildTotal' $buildTotalTime
    if($buildOwned){$buildMutex.ReleaseMutex()}
    $buildMutex.Dispose()
}
