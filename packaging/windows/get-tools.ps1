# Downloads the optional build tools for EndBullet into
# %LOCALAPPDATA%\EndBullet\toolchains, for the current user only. The installer's components
# and the editor's Settings window both run this:
#     get-tools.ps1 -Tools cpp          CMake and the LLVM-MinGW C/C++ compiler
#     get-tools.ps1 -Tools rust         Rust (rustup and cargo), GNU toolchain
#     get-tools.ps1 -Tools source -Version 0.6.0 [-Destination folder]
#                                       the engine's source for games with their own C code (this release's
#                                       engine-source file, checked against the .sha256 beside it)
# Every download comes from the project's own release address and must match the SHA-256
# below before it is opened. The system PATH is not changed: the editor finds the tools itself.
# To update a tool, change its version, address and hash together.
param([string]$Tools = "cpp", [string]$Version = "", [string]$Destination = "", [switch]$Pause)

$ErrorActionPreference = "Stop"

$CMake = @{ name = "cmake"; version = "4.5.1"; marker = "bin\cmake.exe"
    url  = "https://github.com/Kitware/CMake/releases/download/v4.5.1/cmake-4.5.1-windows-x86_64.zip"
    sha  = "bfe6eadb245dc8213e0d3feea316b520cb2aae92f5667ffd76059ba6b05c430c" }
$Llvm = @{ name = "llvm-mingw"; version = "20261215"; marker = "bin\gcc.exe"
    url  = "https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-x86_64.zip"
    sha  = "3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797" }
$Rustup = @{ version = "1.29.4"
    url  = "https://static.rust-lang.org/rustup/archive/1.29.4/x86_64-pc-windows-gnu/rustup-init.exe"
    sha  = "3363f8d4543cb7fc4fccd01acfd3cab48d17d6c2243e4fd8e8cc82db71ad5def" }

$Root = Join-Path $env:LOCALAPPDATA "EndBullet\toolchains"
$Downloads = Join-Path $Root "downloads"

# Windows 10 and 11 come with curl.exe and tar.exe; curl shows progress and is much faster
# than Invoke-WebRequest, tar much faster than Expand-Archive
function Get-Verified($url, $sha, $file) {
    Write-Host "Downloading $url"
    & curl.exe -L --fail --retry 3 --progress-bar -o $file $url
    if ($LASTEXITCODE -ne 0) { throw "the download failed: $url" }
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash -ne $sha) {
        Remove-Item -LiteralPath $file -Force
        throw "the file from $url is not the expected one (SHA-256 differs); it was deleted"
    }
}

function Install-Zip($tool) {
    $dest = Join-Path $Root $tool.name
    $stamp = Join-Path $dest "endbullet-version.txt"
    if ((Test-Path -LiteralPath $stamp) -and ((Get-Content -LiteralPath $stamp) -eq $tool.version)) {
        Write-Host "$($tool.name) $($tool.version) is already installed."
        return
    }
    $zip = Join-Path $Downloads "$($tool.name).zip"
    $unpack = Join-Path $Downloads "$($tool.name)-unpacked"
    Get-Verified $tool.url $tool.sha $zip
    Write-Host "Unpacking $($tool.name)..."
    if (Test-Path -LiteralPath $unpack) { Remove-Item -LiteralPath $unpack -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $unpack | Out-Null
    & tar.exe -xf $zip -C $unpack
    if ($LASTEXITCODE -ne 0) { throw "could not unpack $zip" }
    # each zip holds one folder; it takes the tool's name only once it is complete
    $inner = Get-ChildItem -LiteralPath $unpack | Select-Object -First 1
    if (Test-Path -LiteralPath $dest) { Remove-Item -LiteralPath $dest -Recurse -Force }
    Move-Item -LiteralPath $inner.FullName -Destination $dest
    if (-not (Test-Path -LiteralPath (Join-Path $dest $tool.marker))) { throw "$($tool.name) is missing $($tool.marker)" }
    Set-Content -LiteralPath $stamp -Value $tool.version
    Remove-Item -LiteralPath $unpack, $zip -Recurse -Force
    Write-Host "$($tool.name) $($tool.version) installed in $dest"
}

function Install-Source {
    if (-not $Version) { throw "-Version is needed for the engine source" }
    if (-not $Destination) { $Destination = Join-Path $env:LOCALAPPDATA "EndBullet\engine-source\$Version" }
    $name = "EndBullet-$Version-engine-source.tar.gz"
    $base = "https://github.com/Greddode/EndBullet/releases/download/v$Version"
    $file = Join-Path $Downloads $name
    Write-Host "Downloading $base/$name"
    & curl.exe -L --fail --retry 3 --progress-bar -o $file "$base/$name"
    if ($LASTEXITCODE -ne 0) { throw "the download failed: $base/$name" }
    $sum = (& curl.exe -L --fail --retry 3 -s "$base/$name.sha256" | Out-String).Trim().Split(" ")[0]
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash -ne $sum.ToUpper()) {
        Remove-Item -LiteralPath $file -Force
        throw "the file is not the expected one (SHA-256 differs); it was deleted"
    }
    $unpack = Join-Path $Downloads "engine-source-unpacked"
    if (Test-Path -LiteralPath $unpack) { Remove-Item -LiteralPath $unpack -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $unpack | Out-Null
    & tar.exe -xzf $file -C $unpack
    if ($LASTEXITCODE -ne 0) { throw "could not unpack $file" }
    if (-not (Test-Path -LiteralPath (Join-Path $unpack "source\CMakeLists.txt"))) { throw "the engine source file is missing CMakeLists.txt" }
    New-Item -ItemType Directory -Force -Path $Destination | Out-Null
    $target = Join-Path $Destination "source"
    if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target -Recurse -Force }
    Move-Item -LiteralPath (Join-Path $unpack "source") -Destination $target
    Remove-Item -LiteralPath $unpack, $file -Recurse -Force
    Write-Host "The engine source is in $target"
}

function Install-Rust {
    $init = Join-Path $Downloads "rustup-init.exe"
    Get-Verified $Rustup.url $Rustup.sha $init
    $env:RUSTUP_HOME = Join-Path $Root "rust\rustup"
    $env:CARGO_HOME = Join-Path $Root "rust\cargo"
    $env:RUSTUP_INIT_SKIP_PATH_CHECK = "yes"      # a Rust of the person's own may be there; leave it alone
    & $init -y --no-modify-path --profile minimal --default-host x86_64-pc-windows-gnu --default-toolchain stable
    if ($LASTEXITCODE -ne 0) { throw "rustup-init failed" }
    Remove-Item -LiteralPath $init -Force
    Write-Host "Rust installed in $(Join-Path $Root 'rust')"
}

$failed = $false
try {
    [Console]::Title = "EndBullet: downloading build tools"
    New-Item -ItemType Directory -Force -Path $Downloads | Out-Null
    foreach ($t in $Tools.Split(",")) {
        if ($t -eq "cpp") { Install-Zip $CMake; Install-Zip $Llvm }
        elseif ($t -eq "rust") { Install-Rust }
        elseif ($t -eq "source") { Install-Source }
        else { throw "unknown tool: $t" }
    }
    Write-Host "Done."
} catch {
    $failed = $true
    Write-Host ""
    Write-Host "Failed: $($_.Exception.Message)" -ForegroundColor Red
}
if ($failed -or $Pause) { Read-Host "Press Enter to close" | Out-Null }
if ($failed) { exit 1 }
