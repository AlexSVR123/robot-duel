function Get-PreviewChannel([string]$Branch) {
    if($Branch -ceq 'main' -or $Branch -cnotmatch '\A[A-Za-z0-9][A-Za-z0-9._/-]{0,199}\z' -or $Branch.Contains('..')){throw 'Invalid preview branch.'}
    foreach($buildPart in $Branch.Split('/')){
        if(-not $buildPart -or $buildPart.StartsWith('.') -or $buildPart.EndsWith('.') -or $buildPart.EndsWith('.lock',[StringComparison]::OrdinalIgnoreCase)){throw 'Invalid preview branch.'}
    }
    $buildHash=[Security.Cryptography.SHA256]::Create()
    try{'branch-'+([BitConverter]::ToString($buildHash.ComputeHash([Text.Encoding]::UTF8.GetBytes($Branch))).Replace('-','').ToLowerInvariant().Substring(0,16))}finally{$buildHash.Dispose()}
}

function Get-PreviewVersion([string]$Branch,[string]$Commit,[string]$BuildNumber) {
    if($Commit -cnotmatch '\A[0-9a-fA-F]{40}\z' -or $BuildNumber -cnotmatch '\A[0-9]{1,12}\z'){throw 'Invalid source revision or build number.'}
    'preview-'+(Get-PreviewChannel $Branch)+'-'+$BuildNumber+'-'+$Commit.Substring(0,12).ToLowerInvariant()
}
