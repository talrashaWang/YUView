param(
  [Parameter(Mandatory = $true)]
  [string]$Directory,

  [Parameter(Mandatory = $true)]
  [string]$Output
)

$ErrorActionPreference = 'Stop'

$qtVersion = '5.13'
$useHashForFiles = @('YUView.exe')
$filteredFiles = @('versioninfo.txt')
$repoRoot = Split-Path -Parent $PSScriptRoot
$resolvedDirectory = (Resolve-Path -LiteralPath $Directory).Path

$gitHash = (git -C $repoRoot rev-parse HEAD).Trim()
$gitShortHash = (git -C $repoRoot rev-parse --short HEAD).Trim()
$gitDescribe = (git -C $repoRoot describe --tags 2>$null)
if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($gitDescribe)) {
  $gitDescribe = $gitShortHash
}
else {
  $gitDescribe = $gitDescribe.Trim()
}

$lines = [System.Collections.Generic.List[string]]::new()
$lines.Add("Last Commit: $gitDescribe")
$lines.Add("Last Commit Hash: $gitHash")
$lines.Add("Last Commit Hash Short: $gitShortHash")

Get-ChildItem -LiteralPath $resolvedDirectory -File -Recurse |
  Sort-Object FullName |
  ForEach-Object {
    $relativePath = $_.FullName.Substring($resolvedDirectory.Length).TrimStart('\\')
    if ($filteredFiles -contains $relativePath) {
      return
    }

    $hash = (Get-FileHash -Algorithm MD5 -LiteralPath $_.FullName).Hash.ToLowerInvariant()
    $version = if ($useHashForFiles -contains $relativePath) { $gitHash } else { $qtVersion }
    $lines.Add("{0}, {1}, {2}, {3}" -f $relativePath, $version, $hash, $_.Length)
  }

Set-Content -LiteralPath $Output -Value $lines -Encoding ascii