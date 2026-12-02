function Get-PreviewChannel([string]$Branch) {
    if($Branch -eq 'main' -or $Branch -notmatch '^[A-Za-z0-9][A-Za-z0-9._/-]{0,199}$' -or $Branch.Contains('..')){throw 'Invalid preview branch.'}
    foreach($buildPart in $Branch.Split('/')){
        if(-not $buildPart -or $buildPart.StartsWith('.') -or $buildPart.EndsWith('.') -or $buildPart.EndsWith('.lock',[StringComparison]::OrdinalIgnoreCase)){throw 'Invalid preview branch.'}
    }
    $buildHash=[Security.Cryptography.SHA256]::Create()
    try{'branch-'+([BitConverter]::ToString($buildHash.ComputeHash([Text.Encoding]::UTF8.GetBytes($Branch))).Replace('-','').ToLowerInvariant().Substring(0,16))}finally{$buildHash.Dispose()}
}

function Get-PreviewVersion([string]$Branch,[string]$Commit,[string]$BuildNumber) {
    if($Commit -notmatch '^[0-9a-fA-F]{40}$' -or $BuildNumber -notmatch '^[0-9]{1,12}$'){throw 'Invalid source revision or build number.'}
    'preview-'+(Get-PreviewChannel $Branch)+'-'+$BuildNumber+'-'+$Commit.Substring(0,12).ToLowerInvariant()
}
