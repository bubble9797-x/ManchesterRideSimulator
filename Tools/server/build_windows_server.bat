@echo off
setlocal
set "GOEXE=go.exe"
where go.exe >nul 2>&1
if errorlevel 1 set "GOEXE=%ProgramFiles%\Go\bin\go.exe"
set "OUT=%~dp0..\..\Saved\Server\windows"
if not exist "%OUT%" mkdir "%OUT%" || exit /b 1
pushd "%~dp0..\..\Server" || exit /b 1
set "CGO_ENABLED=0"
set "GOOS=windows"
set "GOARCH=amd64"
set "GOAMD64=v1"
"%GOEXE%" test -count=1 ./... || goto failed
"%GOEXE%" build -trimpath -ldflags "-s -w" -o "%OUT%\ManchesterServer.exe" . || goto failed
popd
copy /y "%~dp0windows\README.txt" "%OUT%\README.txt" >nul || exit /b 1
echo Windows x64 server ready in "%OUT%"
exit /b 0
:failed
popd
exit /b 1
