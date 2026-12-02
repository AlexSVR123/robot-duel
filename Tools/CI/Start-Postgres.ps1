$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
try {
$buildDeadline=[DateTime]::UtcNow.AddMinutes(20)
while(-not(Test-Path -LiteralPath 'D:\Dev\BuildMachine\PostgresConfigReady.json')){
    if([DateTime]::UtcNow -gt $buildDeadline){throw 'PostgreSQL configuration was not prepared.'}
    Start-Sleep -Seconds 2
}
$buildRuntime=[IO.File]::ReadAllText('D:\Dev\BuildMachine\PostgresRuntime.json')|ConvertFrom-Json
$buildServer=Start-Process -FilePath (Join-Path $buildRuntime.Home 'bin\postgres.exe') -ArgumentList @('-D',$buildRuntime.Data) -WindowStyle Hidden -PassThru -RedirectStandardOutput 'D:\Dev\BuildMachine\Logs\postgresql-stdout.log' -RedirectStandardError 'D:\Dev\BuildMachine\Logs\postgresql-stderr.log'
$buildServer.WaitForExit()
if($buildServer.ExitCode -ne 0){throw 'The TeamCity PostgreSQL server stopped with an error.'}
}catch{
    [ordered]@{State='Failed';Detail=$_.Exception.Message;UpdatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath D:\Dev\BuildMachine\PostgresServerState.json -Encoding UTF8
    exit 1
}
