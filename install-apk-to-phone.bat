@echo off
chcp 65001 >nul
echo ========================================================
echo   Installing StarHand Universe XR (com.xreal.starhandxr)
echo   Coexists alongside original Solar Orb (com.xreal.solarorb)
echo ========================================================
powershell -NoProfile -ExecutionPolicy Bypass -Command ^
  "$sdk = Join-Path $env:LOCALAPPDATA 'Android\Sdk\platform-tools\adb.exe'; " ^
  "$adb = if (Test-Path $sdk) { $sdk } else { 'adb' }; " ^
  "$apk = Join-Path $PSScriptRoot 'dist\XREAL-StarHandUniverse-XR-v4.0-MR.apk'; " ^
  "$tmp = Join-Path $env:TEMP 'starhand_install.apk'; " ^
  "Copy-Item -LiteralPath $apk -Destination $tmp -Force; " ^
  "& $adb devices -l; " ^
  "& $adb install -r $tmp; " ^
  "if ($LASTEXITCODE -eq 0) { " ^
  "  & $adb shell pm grant com.xreal.starhandxr android.permission.CAMERA 2>$null; " ^
  "  Write-Host '[SUCCESS] Installed com.xreal.starhandxr (original com.xreal.solarorb untouched!)' -ForegroundColor Green " ^
  "} else { " ^
  "  Write-Host '[HINT] Please connect your phone via USB Debugging and run again.' -ForegroundColor Yellow " ^
  "}"
echo.
pause
