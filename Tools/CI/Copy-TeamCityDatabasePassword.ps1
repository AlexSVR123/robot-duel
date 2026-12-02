$ErrorActionPreference='Stop'
# Run locally on the ASUS. This deliberately never prints a database password.
$buildCredentials=Import-Clixml -LiteralPath 'D:\Dev\BuildMachine\Secrets\PostgresCredentials.xml'
$buildPassword=$buildCredentials.TeamCity.GetNetworkCredential().Password
Set-Clipboard -Value $buildPassword
Write-Host 'Database host: 127.0.0.1; port: 5432; database: teamcity; user: teamcity'
Write-Host 'Database password copied to the ASUS clipboard. Paste it into the TeamCity password field.'
