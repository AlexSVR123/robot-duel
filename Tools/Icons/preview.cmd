@echo off
rem Builds Tools\Icons\preview.cpp with the Visual Studio C++ tools and writes Saved\Icons\icons.bmp (a contact sheet
rem of every weapon icon). Nothing here needs Unreal Engine.
setlocal
set "ROOT=%~dp0..\.."
set "OUT=%ROOT%\Saved\Icons"
if not exist "%OUT%" mkdir "%OUT%"
pushd "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer" || exit /b 1
for /f "usebackq delims=" %%i in (`.\vswhere.exe -latest -products * -property installationPath`) do set "VS=%%i"
popd
if not defined VS echo Visual Studio C++ tools were not found.& exit /b 1
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cl /nologo /O2 /EHsc /std:c++17 /Fo"%OUT%\preview.obj" /Fe"%OUT%\preview.exe" "%~dp0preview.cpp" || exit /b 1
"%OUT%\preview.exe" "%OUT%\icons.bmp"
