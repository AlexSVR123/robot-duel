param([ValidateRange(1,16)][int]$MaximumWorkers=4)
$ErrorActionPreference='Stop'
$buildCores=(Get-CimInstance Win32_ComputerSystem).NumberOfLogicalProcessors
$buildWorkers=[Math]::Min($MaximumWorkers,[Math]::Max(1,$buildCores-1))
$buildReserved=$buildCores-$buildWorkers
$buildPercent=[Math]::Ceiling(100*$buildReserved/$buildCores)
$buildConfig=Join-Path $env:LOCALAPPDATA 'Unreal Engine\Engine\Config\UserEngine.ini'
$buildMarker='; RobotDuel build host shader worker limit'
if(Test-Path -LiteralPath $buildConfig){
    $buildExisting=[IO.File]::ReadAllText($buildConfig)
    if(-not$buildExisting.StartsWith($buildMarker)){throw 'An existing global UserEngine.ini needs review before applying this tuning.'}
}
New-Item -ItemType Directory -Path (Split-Path -Parent $buildConfig) -Force|Out-Null
$buildContents=$buildMarker+"`r`n[DevOptions.Shaders]`r`nNumUnusedShaderCompilingThreads=$buildReserved`r`nNumUnusedShaderCompilingThreadsDuringGame=$buildReserved`r`nPercentageUnusedShaderCompilingThreads=$buildPercent`r`n"
[IO.File]::WriteAllText($buildConfig,$buildContents,[Text.UTF8Encoding]::new($false))
[ordered]@{MaximumWorkers=$buildWorkers;LogicalCores=$buildCores;ReservedCores=$buildReserved;UserConfig=$buildConfig;AppliesTo='Subsequent Unreal processes';ConfiguredUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath D:\Dev\BuildMachine\ShaderWorkerTuning.json -Encoding UTF8
'UNREAL_SHADER_WORKERS_CONFIGURED'
