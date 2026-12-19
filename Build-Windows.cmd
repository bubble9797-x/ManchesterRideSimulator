@echo off
setlocal
if not defined MR_UE_ROOT set "MR_UE_ROOT=C:\Program Files\Epic Games\UE_5.5"
if not exist "%MR_UE_ROOT%\Engine\Build\BatchFiles\Build.bat" (
  echo Unreal Engine 5.5.4 missing. Set MR_UE_ROOT to its installation folder.
  exit /b 1
)
powershell -NoProfile -Command "$v = Get-Content -Raw -LiteralPath (Join-Path $env:MR_UE_ROOT 'Engine\Build\Build.version') -ErrorAction Stop | ConvertFrom-Json; if ($v.MajorVersion -ne 5 -or $v.MinorVersion -ne 5 -or $v.PatchVersion -ne 4) { throw 'Expected Unreal Engine 5.5.4' }"
if errorlevel 1 exit /b 1
pushd "%~dp0" || exit /b 1
if exist M:\ (
  echo The project build uses M:. Free that drive before starting this script.
  popd
  exit /b 1
)
subst M: "%CD%" || (popd & exit /b 1)
call Tools\build_editor.bat || goto failed
call Tools\make_materials.bat || goto failed
call Tools\package_game.bat || goto failed
call Tools\installer\make_installer.bat || goto failed
subst M: /D
echo Created Saved\Installer\ManchesterRide-Setup.exe
popd
exit /b 0
:failed
subst M: /D
popd
exit /b 1
