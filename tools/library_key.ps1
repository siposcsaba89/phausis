# Names the cache of the compiled libraries by its content, for the workflow: library_key.ps1 -Name x64 -Folder FOLDER -Old KEY
param([Parameter(Mandatory)][string]$Name, [Parameter(Mandatory)][string]$Folder, [string]$Old)
$ErrorActionPreference = 'Stop'

$libraries = @(Get-ChildItem $Folder -Recurse -File -Filter *.zip -ErrorAction Ignore | ForEach-Object Name | Sort-Object -Culture '')
$bytes = [Text.Encoding]::UTF8.GetBytes($libraries -join "`n")
$key = "vcpkg-$Name-$([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant())"
$save = $libraries.Count -gt 0 -and $key -ne $Old
"$($libraries.Count) libraries, $($save ? 'saved as' : 'nothing new for') $key"
"key=$key", "save=$($save.ToString().ToLowerInvariant())" >> $env:GITHUB_OUTPUT
