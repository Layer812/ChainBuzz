@echo off
setlocal EnableExtensions
set "PYTHONUTF8=1"
set "PYTHONIOENCODING=utf-8:replace"
set "PYTHONUNBUFFERED=1"
cd /d "%~dp0"
where py >NUL 2>&1
if not errorlevel 1 (
  py -3 tools\run_r21.py %*
) else (
  python tools\run_r21.py %*
)
exit /b %ERRORLEVEL%
