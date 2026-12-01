@echo off
chcp 65001 >nul
echo ========================================================
echo   Building XREAL StarHand Universe XR (com.xreal.starhandxr)
echo ========================================================
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build_apk.ps1"
echo.
pause
