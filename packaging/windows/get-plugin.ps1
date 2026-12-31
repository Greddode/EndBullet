# Downloads a plugin of the store (engine/pluginstore.h) and installs it for this person, or fetches the list.
#     get-plugin.ps1 -Url <address> -Id <id | list> -Sha <sha256 | -> -Folder <plugins folder>
# Same steps as the Linux get-plugin.sh: the SHA-256 must match, no path may leave the package, a plugin.json must be there,
# and the old copy is replaced only when the new one is complete. The state goes to <folder>\.store\<id>.state.
param([string]$Url, [string]$Id, [string]$Sha, [string]$Folder)
$ErrorActionPreference = "Stop"
if ($Id -notmatch '^[a-z0-9_-]+$') { Write-Error "bad plugin id"; exit 2 }     # no dots, slashes or spaces: an id names a folder
$StoreDir = Join-Path $Folder ".store"
New-Item -ItemType Directory -Force -Path $StoreDir | Out-Null
function State($word, $text) { Set-Content -LiteralPath (Join-Path $StoreDir "$Id.state") -Value "$word`n$text" }   # (PowerShell names are not case-sensitive: $s would be $S)
$T = Join-Path ([IO.Path]::GetTempPath()) ("eb-plugin-" + [Guid]::NewGuid().ToString("N"))
try {
    New-Item -ItemType Directory -Force -Path $T | Out-Null
    $file = Join-Path $T "file"
    State "working" "Downloading"
    & curl.exe -fsSL --retry 3 -o $file $Url
    if ($LASTEXITCODE -ne 0) { throw "The download failed ($Url)" }
    if ($Id -eq "list") {
        $first = [IO.File]::ReadAllText($file).TrimStart()
        if (-not $first.StartsWith("{")) { throw "That is not a plugin list" }
        Move-Item -Force -LiteralPath $file -Destination (Join-Path $StoreDir "store.json")
        Set-Content -LiteralPath (Join-Path $StoreDir "address.txt") -Value $Url
        State "done" "List updated"
        return
    }
    State "working" "Checking"
    if ($Sha -eq "-") {       # a package file downloaded by hand: there is no list to check it against, so only a file on this computer
        if (-not $Url.StartsWith("file://")) { throw "A download needs its checksum" }
    } elseif ((Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash.ToLower() -ne $Sha.ToLower()) { throw "The file is not the one expected (checksum differs); nothing was installed" }
    foreach ($entry in (& tar.exe -tzf $file)) { if ($entry -match '^(/|[A-Za-z]:)' -or $entry -match '(^|[/\\])\.\.([/\\]|$)') { throw "The package has a path outside itself; nothing was installed" } }
    State "working" "Unpacking"
    $new = Join-Path $T "new"
    New-Item -ItemType Directory -Force -Path $new | Out-Null
    & tar.exe -xzf $file -C $new
    if ($LASTEXITCODE -ne 0) { throw "Could not unpack the package" }
    if (-not (Test-Path -LiteralPath (Join-Path $new "plugin.json"))) { throw "The package has no plugin.json" }
    if ((Get-Content -Raw -LiteralPath (Join-Path $new "plugin.json")) -notmatch ('"id"\s*:\s*"' + [regex]::Escape($Id) + '"')) { throw "The package is not the plugin $Id (its plugin.json names another)" }
    $dest = Join-Path $Folder $Id
    $old = "$dest.old"
    if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Recurse -Force }
    if (Test-Path -LiteralPath $dest) { Move-Item -LiteralPath $dest -Destination $old }
    Move-Item -LiteralPath $new -Destination $dest
    if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Recurse -Force }
    if ($Sha -eq "-") { State "done" "Installed from a file (not checked against the store list)" } else { State "done" "Installed" }
} catch {
    State "failed" $_.Exception.Message
} finally {
    if (Test-Path -LiteralPath $T) { Remove-Item -LiteralPath $T -Recurse -Force -ErrorAction SilentlyContinue }
}
