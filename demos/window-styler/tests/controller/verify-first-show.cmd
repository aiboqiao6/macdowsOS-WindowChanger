@echo off
setlocal
pushd "%~dp0" || exit /b 2
set "report=first-show-%RANDOM%-%RANDOM%.log"
echo Switching briefly to an isolated Windows desktop for one Qt startup.
echo Report: %report%
".\IsolatedDesktopRunner.exe" --active --timeout-ms 45000 --startup-desktop ".\ControllerQtTests.exe" ".\ControllerQtTestHost.exe" --desktop-title-first-paint ".\QtInlineTargets.exe" > "%report%" 2>&1
set "result=%ERRORLEVEL%"
type "%report%"
echo Exit code: %result% >> "%report%"
popd
exit /b %result%
