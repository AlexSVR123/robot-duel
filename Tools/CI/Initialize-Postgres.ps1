param([switch]$Resume)
$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildStatus='D:\Dev\BuildMachine\PostgresReady.json'
try {
    $buildRuntime=[IO.File]::ReadAllText('D:\Dev\BuildMachine\PostgresRuntime.json')|ConvertFrom-Json
    $buildBin=Join-Path $buildRuntime.Home 'bin'
    $buildSecrets='D:\Dev\BuildMachine\Secrets'
    New-Item -ItemType Directory -Path $buildSecrets -Force|Out-Null
    $buildAcl=Get-Acl -LiteralPath $buildSecrets
    $buildAcl.SetAccessRuleProtection($true,$false)
    foreach($buildExistingRule in @($buildAcl.Access)){$buildAcl.RemoveAccessRuleAll($buildExistingRule)}
    foreach($buildSid in @([Security.Principal.WindowsIdentity]::GetCurrent().User,[Security.Principal.SecurityIdentifier]::new('S-1-5-18'))){
        $buildRule=New-Object Security.AccessControl.FileSystemAccessRule($buildSid,'FullControl','ContainerInherit,ObjectInherit','None','Allow')
        $buildAcl.AddAccessRule($buildRule)
    }
    if(-not$Resume){Set-Acl -LiteralPath $buildSecrets -AclObject $buildAcl}
    $buildSecretFile=Join-Path $buildSecrets 'PostgresCredentials.xml'
    $buildExistingData=Test-Path -LiteralPath $buildRuntime.Data
    if($buildExistingData -and -not$Resume){throw 'PostgreSQL data directory already exists; inspect before initialization.'}
    function New-BuildPassword { $buildBytes=New-Object byte[] 32;$buildRng=[Security.Cryptography.RandomNumberGenerator]::Create();try{$buildRng.GetBytes($buildBytes);return [Convert]::ToBase64String($buildBytes)}finally{$buildRng.Dispose()} }
    if($buildExistingData){
        if(([IO.File]::ReadAllText((Join-Path $buildRuntime.Data 'PG_VERSION'))).Trim() -ne '18'){throw 'Unexpected PostgreSQL data version.'}
        $buildCredentials=Import-Clixml -LiteralPath $buildSecretFile
        $buildAdminPassword=$buildCredentials.Admin.GetNetworkCredential().Password
        $buildTeamCityPassword=$buildCredentials.TeamCity.GetNetworkCredential().Password
    }else{
    $buildAdminPassword=New-BuildPassword
    $buildTeamCityPassword=New-BuildPassword
    $buildAdminCredential=New-Object Management.Automation.PSCredential('postgres',(ConvertTo-SecureString $buildAdminPassword -AsPlainText -Force))
    $buildTeamCityCredential=New-Object Management.Automation.PSCredential('teamcity',(ConvertTo-SecureString $buildTeamCityPassword -AsPlainText -Force))
    [pscustomobject]@{Admin=$buildAdminCredential;TeamCity=$buildTeamCityCredential}|Export-Clixml -LiteralPath $buildSecretFile -Depth 5
    $buildPwFile=Join-Path $buildSecrets 'initdb-password.txt'
    [IO.File]::WriteAllText($buildPwFile,$buildAdminPassword,[Text.UTF8Encoding]::new($false))
    & (Join-Path $buildBin 'initdb.exe') -D $buildRuntime.Data -U postgres '--auth=scram-sha-256' '--encoding=UTF8' '--locale=C' "--pwfile=$buildPwFile" *> (Join-Path $buildSecrets 'initdb.log')
    if($LASTEXITCODE -ne 0){throw 'PostgreSQL initialization failed; inspect the protected local initdb log.'}
    Remove-Item -LiteralPath $buildPwFile
    @"
listen_addresses = '127.0.0.1'
port = 5432
password_encryption = 'scram-sha-256'
shared_buffers = '128MB'
max_connections = 100
"@|Add-Content -LiteralPath (Join-Path $buildRuntime.Data 'postgresql.conf') -Encoding ASCII
    }
    [IO.File]::WriteAllText('D:\Dev\BuildMachine\PostgresConfigReady.json','{"State":"Configured"}')
    $buildDeadline=[DateTime]::UtcNow.AddMinutes(3)
    do {
        & (Join-Path $buildBin 'pg_isready.exe') -h 127.0.0.1 -p 5432 -q
        if($LASTEXITCODE -eq 0){break}
        if([DateTime]::UtcNow -gt $buildDeadline){throw 'The PostgreSQL server task did not become ready.'}
        Start-Sleep -Seconds 2
    }while($true)
    $buildSql=Join-Path $buildSecrets 'create-teamcity.sql'
    $env:PGPASSWORD=$buildAdminPassword
    $buildRoleExists=& (Join-Path $buildBin 'psql.exe') -h 127.0.0.1 -p 5432 -U postgres -d postgres -tAc "SELECT count(*) FROM pg_roles WHERE rolname='teamcity';"
    if($LASTEXITCODE -ne 0){throw 'PostgreSQL admin verification failed.'}
    $buildDbExists=& (Join-Path $buildBin 'psql.exe') -h 127.0.0.1 -p 5432 -U postgres -d postgres -tAc "SELECT count(*) FROM pg_database WHERE datname='teamcity';"
    if($LASTEXITCODE -ne 0){throw 'PostgreSQL database existence check failed.'}
    $buildSqlText=''
    if(($buildRoleExists -join '').Trim() -eq '0'){$buildSqlText+="CREATE ROLE teamcity LOGIN PASSWORD '$buildTeamCityPassword' NOSUPERUSER NOCREATEDB NOCREATEROLE;`n"}
    if(($buildDbExists -join '').Trim() -eq '0'){$buildSqlText+="CREATE DATABASE teamcity OWNER teamcity ENCODING 'UTF8' LC_COLLATE 'C' LC_CTYPE 'C' TEMPLATE template0;`n"}
    [IO.File]::WriteAllText($buildSql,$buildSqlText,[Text.UTF8Encoding]::new($false))
    & (Join-Path $buildBin 'psql.exe') -h 127.0.0.1 -p 5432 -U postgres -d postgres -v ON_ERROR_STOP=1 -f $buildSql *> (Join-Path $buildSecrets 'create-database.log')
    if($LASTEXITCODE -ne 0){throw 'TeamCity database creation failed; inspect the protected database log.'}
    & (Join-Path $buildBin 'psql.exe') -h 127.0.0.1 -p 5432 -U postgres -d teamcity -v ON_ERROR_STOP=1 -c 'CREATE SCHEMA IF NOT EXISTS teamcity AUTHORIZATION teamcity;' *> (Join-Path $buildSecrets 'create-schema.log')
    if($LASTEXITCODE -ne 0){throw 'TeamCity schema creation failed.'}
    Remove-Item -LiteralPath $buildSql
    $env:PGPASSWORD=$buildTeamCityPassword
    $buildProbe=& (Join-Path $buildBin 'psql.exe') -h 127.0.0.1 -p 5432 -U teamcity -d teamcity -tAc 'SELECT current_database(), current_user;'
    if($LASTEXITCODE -ne 0 -or ($buildProbe -join '') -notmatch 'teamcity\|teamcity'){throw 'TeamCity database credential verification failed.'}
    Remove-Item Env:\PGPASSWORD
    # pg_ctl keeps the server running; the preparation script registers logon startup.
    [ordered]@{State='Ready';Host='127.0.0.1';Port=5432;Database='teamcity';User='teamcity';Version='18.7';PasswordStoredWithWindowsDPAPI=$true;VerifiedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath $buildStatus -Encoding UTF8
} catch {
    [ordered]@{State='Failed';Detail=$_.Exception.Message;UpdatedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath $buildStatus -Encoding UTF8
    exit 1
} finally {if(Test-Path Env:\PGPASSWORD){Remove-Item Env:\PGPASSWORD}}
