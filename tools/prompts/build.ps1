# Build the two prompt instruments in this directory.
#
#   pwsh tools\prompts\build.ps1                     # both, into build\tools
#   pwsh tools\prompts\build.ps1 -Only controls_probe
#   pwsh tools\prompts\build.ps1 -Out D:\scratch\bin
#
# Toolchain: clang-cl on PATH (Visual Studio Build Tools + LLVM), the same one tools\build\*.ps1 use; set $env:XC2_ENV
# to a script that puts it there and this loads it first. dump_wilay needs nothing else. controls_probe links the
# runtime, so third_party\fefw-recomp\build\runtime-gfx has to be built once - docs/BUILD.md has the two cmake lines
# that configure and build nxrt + nxrt_gfx.
param(
    [string]$Out,
    [ValidateSet('all', 'dump_wilay', 'controls_probe')][string]$Only = 'all',
    # controls_probe links the runtime and the build refreshes it first; skip that when it is known current.
    [switch]$NoRuntime
)
$ErrorActionPreference = 'Stop'

$here = $PSScriptRoot
$root = Split-Path -Parent (Split-Path -Parent $here)
$rt = Join-Path $root 'third_party\fefw-recomp'
if (-not $Out) { $Out = Join-Path $root 'build\tools' }
if (-not [System.IO.Path]::IsPathRooted($Out)) { $Out = Join-Path (Get-Location).Path $Out }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
# clang-cl reads /Fo as a directory only when it ends with a separator.
$objDir = Join-Path $Out 'obj'
New-Item -ItemType Directory -Force -Path $objDir | Out-Null
$objDir = $objDir.TrimEnd('\') + '\'

if ($env:XC2_ENV) {
    if (-not (Test-Path $env:XC2_ENV)) { throw "XC2_ENV points at a file that does not exist: $env:XC2_ENV" }
    . $env:XC2_ENV | Out-Null
}
$cc = Get-Command clang-cl.exe -ErrorAction SilentlyContinue
if (-not $cc) { throw 'no clang-cl.exe on PATH: run this from a shell that has Visual Studio Build Tools + LLVM, or set $env:XC2_ENV' }

$common = @('/nologo', '/std:c++20', '/O2', '/EHsc', '/D_CRT_SECURE_NO_WARNINGS')

function Build-One([string]$Name, [string[]]$Inc, [string[]]$Src, [string[]]$Link) {
    $exe = Join-Path $Out ($Name + '.exe')
    $cargs = @($common)
    foreach ($i in $Inc) { $cargs += ('/I' + $i) }
    $cargs += $Src
    $cargs += ('/Fe:' + $exe)
    $cargs += ('/Fo:' + $objDir)
    if ($Link.Count) { $cargs += '/link'; $cargs += $Link }
    $out = & clang-cl.exe @cargs 2>&1
    if ($LASTEXITCODE -ne 0) {
        $out | ForEach-Object { Write-Host "  $_" }
        throw "$Name did not build (exit $LASTEXITCODE)"
    }
    $warn = @($out | Where-Object { $_ -match 'warning:' })
    $note = ''
    if ($warn.Count) { $note = " ($($warn.Count) warning(s))" }
    Write-Host ("  {0} -> {1}{2}" -f $Name, $exe, $note)
}

if ($Only -eq 'all' -or $Only -eq 'dump_wilay') {
    # tegra_tiling + bc7decomp + lodepng are vendored next to the runtime's own tools; nothing else is needed.
    $inc = @(
        (Join-Path $rt 'tools\tiling\include'),
        (Join-Path $rt 'tools\textures\third_party\bc7enc_rdo')
    )
    $src = @(
        (Join-Path $here 'dump_wilay.cpp'),
        (Join-Path $rt 'tools\tiling\src\tegra_tiling.cpp'),
        (Join-Path $rt 'tools\textures\third_party\bc7enc_rdo\bc7decomp.cpp'),
        (Join-Path $rt 'tools\textures\third_party\bc7enc_rdo\lodepng.cpp')
    )
    Build-One 'dump_wilay' $inc $src @()
}

if ($Only -eq 'all' -or $Only -eq 'controls_probe') {
    $gfx = Join-Path $rt 'build\runtime-gfx'
    $libs = @(
        (Join-Path $gfx 'nxrt_gfx.lib'),
        (Join-Path $gfx 'nxrt.lib'),
        (Join-Path $gfx '_deps\sdl3-build\SDL3-static.lib')
    )
    $missing = @($libs | Where-Object { -not (Test-Path $_) })
    if ($missing.Count) {
        $msg = "the runtime is not built: missing " + ($missing -join ', ')
        $msg += ". Build it once with the two cmake lines in docs/BUILD.md (-S third_party/fefw-recomp/runtime"
        $msg += " -B third_party/fefw-recomp/build/runtime-gfx, then --target nxrt nxrt_gfx)."
        throw $msg
    }
    # The probe answers with whatever parser it linked, so a stale lib reports a stale answer - it read a factory
    # binding as a broken section header for a day. Rebuild the two targets: ninja does nothing when they are current,
    # and an incremental catch-up is well under a minute.
    $cmake = Get-Command cmake -ErrorAction SilentlyContinue
    if ($cmake -and -not $NoRuntime) {
        & cmake --build $gfx --target nxrt nxrt_gfx 2>&1 | ForEach-Object { if ($_ -match 'error|Error') { Write-Host "  $_" } }
        if ($LASTEXITCODE -ne 0) { throw "rebuilding the runtime failed (exit $LASTEXITCODE)" }
    } else {
        $newest = Get-ChildItem (Join-Path $rt 'runtime\src') -Recurse -File -Include *.cpp, *.h |
            Sort-Object LastWriteTime -Descending | Select-Object -First 1
        $lib = Get-Item (Join-Path $gfx 'nxrt_gfx.lib')
        if ($newest -and $newest.LastWriteTime -gt $lib.LastWriteTime) {
            Write-Warning ("nxrt_gfx.lib is older than {0}: the probe may report an old parser. Put cmake on PATH, or rebuild the runtime." -f $newest.Name)
        }
    }
    $sdl = Join-Path $gfx '_deps\sdl3-src\include'
    # parse_settings and the resolver both come from nxrt_gfx.lib, which is why the refresh above is not optional: the
    # probe reports the parser it linked, not the one in the checkout.
    $inc = @(
        (Join-Path $rt 'runtime\include'),
        (Join-Path $rt 'runtime\src\gfx'),
        $sdl
    )
    $src = @( (Join-Path $here 'controls_probe.cpp') )
    $syslib = @('user32.lib', 'winmm.lib', 'advapi32.lib', 'ole32.lib', 'oleaut32.lib', 'shell32.lib', 'gdi32.lib', 'imm32.lib', 'setupapi.lib', 'version.lib')
    Build-One 'controls_probe' $inc $src (@($libs) + $syslib)
}

Write-Host "prompt tools in $Out"
