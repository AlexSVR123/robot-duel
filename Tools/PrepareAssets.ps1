param()
. "$PSScriptRoot\UnrealEnvironment.ps1"
$Expected = @(
    'Content\RobotDuel\Generated\V1\M_RD_BulletTraceV5.uasset',
    'Content\RobotDuel\NiagaraFire\NS_RD_SurfaceFireV1.uasset',
    'Content\RobotDuel\NiagaraFire\NS_RD_FuelJetV1.uasset',
    'Content\RobotDuel\NiagaraFire\NS_RD_FireBurstV1.uasset',
    'Content\Winter\FX\NS_FP_Snow.uasset',
    'Content\Winter\FX\NS_FP_Veil.uasset',
    'Content\Alesino\FX\NS_AL_Leaves.uasset'
)
$Missing = @($Expected | Where-Object { -not (Test-Path -LiteralPath (Join-Path $ProjectRoot $_)) })
if ($Missing.Count -eq 0) { Write-Host 'All generated effects and the current bullet-tracer material are present.'; return }
$LogPath = Join-Path $ProjectRoot 'Saved\Logs\PrepareAssets.log'
New-Item -ItemType Directory -Path (Split-Path -Parent $LogPath) -Force | Out-Null
# Rendering is required to compile Niagara. Do not add -NullRHI.
$AuthorArgs = @(
    ('"{0}"' -f $ProjectFile),
    '/Engine/Maps/Entry?game=/Script/Engine.GameModeBase',
    '-game', '-Multiprocess', '-RenderOffscreen', '-windowed', '-ForceRes', '-ResX=640', '-ResY=360',
    '-unattended', '-nosplash', '-nosound', '-nosteam', '-NoLiveCoding',
    ('-abslog="{0}"' -f $LogPath),
    '-ExecCmds="rd.NiagaraFireAuthor,rd.FrostFxAuthor,rd.AlesinoFx quit"'
)
$Author = Start-Process -FilePath $EditorApplication -ArgumentList $AuthorArgs -PassThru -WindowStyle Hidden
if (-not $Author.WaitForExit(1800000)) {
    Stop-Process -Id $Author.Id -ErrorAction SilentlyContinue
    throw "Asset authoring exceeded 30 minutes. See $LogPath"
}
if ($Author.ExitCode -ne 0) { throw "Asset authoring failed. See $LogPath" }
$LogText = Get-Content -LiteralPath $LogPath -Raw
foreach ($Marker in @('NIAGARA_FIRE_AUTHOR_COMPLETE success=1','FROST_FX_AUTHOR_COMPLETE success=1','ALESINO_FX_COMPLETE success=1')) {
    if (-not $LogText.Contains($Marker)) { throw "Missing authoring confirmation: $Marker. See $LogPath" }
}
foreach ($RelativePath in $Expected) {
    if (-not (Test-Path -LiteralPath (Join-Path $ProjectRoot $RelativePath))) { throw "Missing generated asset: $RelativePath" }
}
Write-Host 'Fire, snow and autumn-leaf Niagara systems generated successfully.'
