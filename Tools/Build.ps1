param(
    [ValidateSet('RobotDuelEditor','RobotDuel')][string]$Target = 'RobotDuelEditor',
    [ValidateSet('Development','Shipping')][string]$Configuration = 'Development',
    [ValidateRange(1,64)][int]$MaxParallelActions = 2
)
. "$PSScriptRoot\UnrealEnvironment.ps1"
if ($Target -eq 'RobotDuelEditor' -and $Configuration -eq 'Shipping') { throw 'Use Development for the editor target.' }
Push-Location -LiteralPath $ProjectRoot
try {
    & $BuildBatch $Target Win64 $Configuration "-Project=$ProjectFile" -WaitMutex -NoHotReloadFromIDE "-MaxParallelActions=$MaxParallelActions"
    if ($LASTEXITCODE -ne 0) { throw "Unreal Build Tool failed with exit code $LASTEXITCODE" }
} finally { Pop-Location }
