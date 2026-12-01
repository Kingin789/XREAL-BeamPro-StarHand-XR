@echo off
chcp 65001 >nul
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$sdk = Join-Path $env:LOCALAPPDATA 'Android\Sdk\platform-tools\adb.exe'; " ^
  "$adb = if (Test-Path $sdk) { $sdk } else { 'adb' }; " ^
  "& $adb shell am start -n com.xreal.starhandxr/.MainActivity"
