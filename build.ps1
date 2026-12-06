# Local build helper: configures with the MSVC toolchain found by vswhere and builds Release.
param([string]$Config = "Release")
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "MSVC build tools not found" }
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=$Config && cmake --build build"
cmd /c $cmd
exit $LASTEXITCODE
