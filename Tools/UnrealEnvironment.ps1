$ErrorActionPreference = 'Stop'
$ProjectRoot = Split-Path -Parent $PSScriptRoot
$ProjectFile = Join-Path $ProjectRoot 'RobotDuel.uproject'
if (-not $env:UE_ROOT) { throw 'Set UE_ROOT to your Unreal Engine 5.8 installation folder first.' }
$EngineRoot = [IO.Path]::GetFullPath($env:UE_ROOT)
$BuildBatch = Join-Path $EngineRoot 'Engine\Build\BatchFiles\Build.bat'
$RunUAT = Join-Path $EngineRoot 'Engine\Build\BatchFiles\RunUAT.bat'
$EditorCommand = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$EditorApplication = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
foreach ($Required in @($ProjectFile, $BuildBatch, $RunUAT, $EditorCommand, $EditorApplication)) {
    if (-not (Test-Path -LiteralPath $Required -PathType Leaf)) { throw "Required file is missing: $Required" }
}
