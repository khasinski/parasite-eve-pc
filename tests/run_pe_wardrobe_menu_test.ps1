# -Sanitize: build with AddressSanitizer and UBSan (clang), so a bad read or write stops the test.
param([string]$BuildDirectory, [switch]$Sanitize)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
if (!$BuildDirectory) { $BuildDirectory=Join-Path $root 'build-mods' }
$cache=[IO.File]::ReadAllText((Join-Path $BuildDirectory 'CMakeCache.txt'))
$match=[regex]::Match($cache,'(?m)^CMAKE_C_COMPILER:(?:STRING|FILEPATH)=(.+)\r?$')
if (!$match.Success) { throw 'Configure the native CMake build first.' }
$compiler=$match.Groups[1].Value.Trim()
$output=Join-Path $BuildDirectory 'test-pe-mod-wardrobe-menu.exe'
$compileArgs=@('-D__psyz','-DPE_MODS=1','-DPE_INTERFACE_TEXT_FALLBACK=1','-std=c11','-O1','-fno-strict-aliasing','-Wno-pointer-sign')
foreach ($path in @('include','mods/host','mods/pe_wardrobe','third_party/psyz/psyz/include','third_party/psyz/external/SDL/include')) {
    $compileArgs+='-I'; $compileArgs+=Join-Path $root $path
}
$compileArgs+=Join-Path $root 'tests/pe_mod_wardrobe_menu_test.c'
if ($Sanitize) { $compileArgs+=@('-g','-fsanitize=address,undefined','-fno-sanitize-recover=undefined') }
$compileArgs+='-o'; $compileArgs+=$output
& $compiler @compileArgs
if ($LASTEXITCODE -ne 0) { throw 'Wardrobe menu test compilation failed.' }
& $output
if ($LASTEXITCODE -ne 0) { throw 'Wardrobe menu regression test failed.' }
