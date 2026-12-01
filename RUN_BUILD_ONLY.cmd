@echo off
setlocal EnableExtensions
set "PYTHONUTF8=1"
set "PYTHONIOENCODING=utf-8:replace"
cd /d "%~dp0"
python tools\generate_afterglow_relay.py music\Afterglow_Relay.vgm
if errorlevel 1 exit /b 1
python tools\build_playlist.py music src\song_data.h
if errorlevel 1 exit /b 1
pio run -e atom-voices3r
exit /b %ERRORLEVEL%
