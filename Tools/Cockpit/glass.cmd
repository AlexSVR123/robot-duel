@echo off
rem Builds Tools\Cockpit\glass.cpp with the Visual Studio C++ tools and writes Saved\Cockpit\glass.bmp: the windscreen
rem with its dust, mud and cracks under the sun you ask for. Nothing here needs Unreal Engine.
rem   glass.cmd [style] [sun yaw] [sun height] [dust 0..1] [blows] [mud] [seed]
setlocal
set "ROOT=%~dp0..\.."
set "OUT=%ROOT%\Saved\Cockpit"
if not exist "%OUT%" mkdir "%OUT%"
pushd "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer" || exit /b 1
for /f "usebackq delims=" %%i in (`.\vswhere.exe -latest -products * -property installationPath`) do set "VS=%%i"
popd
if not defined VS echo Visual Studio C++ tools were not found.& exit /b 1
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cl /nologo /O2 /EHsc /std:c++17 /Fo"%OUT%\glass.obj" /Fe"%OUT%\glass.exe" "%~dp0glass.cpp" || exit /b 1
"%OUT%\glass.exe" "%OUT%\glass.bmp" %*
