param([string]$BuildDirectory)
# Builds and runs CTest's mod-collection (mods/CMakeLists.txt) in a configured PE_MODS build with
# BUILD_TESTING on. The target owns the source list, importer core and psyz link, so this helper
# can't fall behind the code the way a hand-written compile line did.
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
if (!$BuildDirectory) { $BuildDirectory=Join-Path $root 'build-mods' }
$cache=[IO.File]::ReadAllText((Join-Path $BuildDirectory 'CMakeCache.txt'))
function Get-CacheValue([string]$name) {
    $match=[regex]::Match($cache,"(?m)^$([regex]::Escape($name)):[A-Z]+=(.+?)\r?$")
    if (!$match.Success) { throw "Configure the native CMake build first ($name missing)." }
    return $match.Groups[1].Value.Trim()
}
$cmake=Get-CacheValue 'CMAKE_COMMAND'
$ctest=Get-CacheValue 'CMAKE_CTEST_COMMAND'
if (!(Test-Path $ctest)) {   # some toolchains ship cmake without ctest: use the one on PATH
    $found=Get-Command ctest -ErrorAction SilentlyContinue
    if (!$found) { throw "ctest not found ($ctest, nor on PATH)." }
    $ctest=$found.Source
}
if ((Get-CacheValue 'PE_MODS') -notmatch '^(ON|TRUE|1)$' -or (Get-CacheValue 'BUILD_TESTING') -notmatch '^(ON|TRUE|1)$') {
    throw 'The collection test needs a build configured with -DPE_MODS=ON -DBUILD_TESTING=ON.'
}
& $cmake --build $BuildDirectory --target test-mod-collection
if ($LASTEXITCODE -ne 0) { throw 'Collection test compilation failed.' }
& $ctest --test-dir $BuildDirectory -R '^mod-collection$' --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'Collection regression test failed.' }
