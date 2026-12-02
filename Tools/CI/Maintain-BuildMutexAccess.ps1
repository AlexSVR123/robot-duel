$ErrorActionPreference='Stop';$ProgressPreference='SilentlyContinue'
$buildHeld=New-Object 'Collections.Generic.List[Threading.Mutex]'
try{
    $buildUser=[Security.Principal.WindowsIdentity]::GetCurrent().User
    $buildPrincipals=@($buildUser,[Security.Principal.SecurityIdentifier]::new('S-1-5-18'),[Security.Principal.SecurityIdentifier]::new('S-1-5-32-544'))
    foreach($buildName in @('Global\BuildboxHeavyWork','Global\RobotDuelBranchCheck')){
        $buildSecurity=[Security.AccessControl.MutexSecurity]::new()
        foreach($buildPrincipal in $buildPrincipals){$buildSecurity.AddAccessRule([Security.AccessControl.MutexAccessRule]::new($buildPrincipal,[Security.AccessControl.MutexRights]::FullControl,[Security.AccessControl.AccessControlType]::Allow))}
        $buildCreated=$false
        $buildMutex=[Threading.Mutex]::new($false,$buildName,[ref]$buildCreated,$buildSecurity)
        $buildActual=$buildMutex.GetAccessControl()
        $buildActual.SetAccessRule([Security.AccessControl.MutexAccessRule]::new($buildUser,[Security.AccessControl.MutexRights]::FullControl,[Security.AccessControl.AccessControlType]::Allow))
        $buildMutex.SetAccessControl($buildActual)
        $buildHeld.Add($buildMutex)
    }
    # Keep handles, without acquiring either mutex, so legacy callers always open
    # the session-independent ACL instead of creating a logon-specific object.
    @{State='Ready';OwnerSid=$buildUser.Value;Mutexes=@('Global\BuildboxHeavyWork','Global\RobotDuelBranchCheck');AcquiredForWork=$false;StartedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath D:\Dev\BuildMachine\MutexGuardReady.json -Encoding UTF8
    while($true){Start-Sleep -Seconds 60}
}catch{
    @{State='Failed';Detail=$_.Exception.Message}|ConvertTo-Json|Set-Content -LiteralPath D:\Dev\BuildMachine\MutexGuardReady.json -Encoding UTF8
    exit 1
}finally{foreach($buildMutex in $buildHeld){$buildMutex.Dispose()}}
