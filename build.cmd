@echo off
setlocal
cd /d "%~dp0"
if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" goto ready
set "VS="
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (
  echo Install x64 C++ Build Tools and Windows SDK or use the x64 native tools prompt.
  exit /b 1
)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
:ready
if not exist out mkdir out
pushd out
ml64 /nologo /c /Foguard.obj ..\native\guard.asm || exit /b 1
cl /nologo /MP /O2 /GS /utf-8 /W4 /WX /std:c17 /Zl /fp:precise /c ..\native\*.c || exit /b 1
link /nologo /machine:x64 /nodefaultlib /incremental:no /dynamicbase /nxcompat /highentropyva /subsystem:windows /entry:entry /map:studio.map /out:ElectronicHollywood.exe guard.obj system.obj model.obj raster.obj lighting.obj scene.obj drama.obj navigation.obj prompt.obj provider.obj portrait.obj fit.obj reconstruct.obj relief.obj expression.obj micro.obj ocular.obj makeup.obj fitting.obj cast.obj audition.obj oral.obj tissue.obj cheek.obj head.obj cervical.obj motion.obj active.obj forward.obj walk.obj intent.obj load.obj cargo.obj haul.obj coupling.obj rigid.obj flight.obj skid.obj contact.obj response.obj drive.obj fibre.obj fall.obj tumble.obj righting.obj impact.obj gel.obj solid.obj envelope.obj tendon.obj recovery.obj dynamics.obj team.obj tandem.obj brace.obj slip.obj transport.obj grip.obj loads.obj soft.obj shoulder.obj sleeve.obj reach.obj limb.obj actor.obj anatomy.obj life.obj skeleton.obj viscera.obj cafe.obj harbor.obj jpeg.obj media.obj files.obj asset.obj catalog.obj studio.obj ui.obj tests.obj kernel32.lib user32.lib gdi32.lib comdlg32.lib advapi32.lib winhttp.lib || exit /b 1
dumpbin /imports ElectronicHollywood.exe > imports.txt || exit /b 1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File ..\scripts\audit-native.ps1 || exit /b 1
if /i "%~1"=="test" (
  ElectronicHollywood.exe --test
  if not errorlevel 0 exit /b 1
  if errorlevel 1 exit /b 1
)
popd
echo Built out\ElectronicHollywood.exe
