param(
    [switch]$Install,
    [ValidateSet('full', 'beampro')]
    [string]$InstallVariant = 'full'
)

$ErrorActionPreference = 'Stop'
$projRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$mainDir  = Join-Path $projRoot 'android\app\src\main'
$distDir  = Join-Path $projRoot 'dist'
$stageDir = Join-Path $env:TEMP 'starhandxr_build'

$javaHome   = 'C:\Program Files\Android\Android Studio\jbr'
$sdkRoot    = "$env:LOCALAPPDATA\Android\Sdk"
$buildTools = "$sdkRoot\build-tools\36.0.0"
$androidJar = "$sdkRoot\platforms\android-36\android.jar"
$ndkClang   = "$sdkRoot\ndk\28.2.13676358\toolchains\llvm\prebuilt\windows-x86_64\bin\aarch64-linux-android28-clang++.cmd"
$llvmNm     = "$sdkRoot\ndk\28.2.13676358\toolchains\llvm\prebuilt\windows-x86_64\bin\llvm-nm.exe"

$java      = "$javaHome\bin\java.exe"
$javac     = "$javaHome\bin\javac.exe"
$keytool   = "$javaHome\bin\keytool.exe"
$aapt2     = "$buildTools\aapt2.exe"
$d8jar     = "$buildTools\lib\d8.jar"
$zipalign  = "$buildTools\zipalign.exe"
$apksigner = "$buildTools\apksigner.bat"
$adb       = "$sdkRoot\platform-tools\adb.exe"

Write-Host "=== [0] Syncing Web Assets & Staging Pure-ASCII Dual-Edition Build Workspace ===" -ForegroundColor Cyan
$wwwDest = Join-Path $mainDir 'assets\www'
New-Item -ItemType Directory -Force -Path $wwwDest, $distDir | Out-Null
$webSrc = Join-Path $projRoot 'web'
if (Test-Path -LiteralPath $webSrc) {
    Copy-Item -Path (Join-Path $webSrc '*') -Destination $wwwDest -Recurse -Force
}

if (Test-Path -LiteralPath $stageDir) {
    Remove-Item -LiteralPath $stageDir -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $stageDir | Out-Null
Copy-Item -LiteralPath (Join-Path $projRoot 'android\app\nrsdk_runtime.dex') -Destination (Join-Path $stageDir 'nrsdk_runtime.dex') -Force

$keystore = "$env:USERPROFILE\.android\debug.keystore"
if (-not (Test-Path -LiteralPath $keystore)) {
    New-Item -ItemType Directory -Force -Path (Split-Path $keystore) | Out-Null
    & $keytool -genkeypair -v -keystore $keystore -storepass android -alias androiddebugkey -keypass android -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug,O=Android,C=US"
}

$pyPack = "$stageDir\pack_apk.py"
$pyCode = @"
import os, sys, zipfile

apk_path, dex_dir, assets_root, jni_dir = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
store_exts = {'.gz', '.webp', '.png', '.jpg', '.jpeg', '.mp3', '.mp4', '.wav', '.ogg', '.glb', '.so', '.dat', '.astc', '.bin'}

with zipfile.ZipFile(apk_path, 'a') as zf:
    for fn in sorted(os.listdir(dex_dir)):
        if fn.endswith('.dex'):
            zf.write(os.path.join(dex_dir, fn), fn, compress_type=zipfile.ZIP_DEFLATED, compresslevel=1)
    for root, _, files in os.walk(assets_root):
        for fn in files:
            full = os.path.join(root, fn)
            rel = os.path.relpath(full, assets_root).replace('\\', '/')
            ext = os.path.splitext(fn)[1].lower()
            ctype = zipfile.ZIP_STORED if ext in store_exts else zipfile.ZIP_DEFLATED
            zf.write(full, 'assets/' + rel, compress_type=ctype, compresslevel=None if ctype == zipfile.ZIP_STORED else 1)
    for fn in sorted(os.listdir(jni_dir)):
        if fn.endswith('.so'):
            zf.write(os.path.join(jni_dir, fn), 'lib/arm64-v8a/' + fn, compress_type=zipfile.ZIP_STORED)
"@
[System.IO.File]::WriteAllText($pyPack, $pyCode, (New-Object System.Text.UTF8Encoding($false)))

function Invoke-StarHandVariantBuild {
    param(
        [string]$VariantTag,
        [string]$Title,
        [string]$VersionName,
        [bool]$BeamProSmooth,
        [string]$DistFileName,
        [string]$CnFileName,
        [bool]$SyncSoToProject
    )

    Write-Host "`n================================================================================" -ForegroundColor Magenta
    Write-Host ">>> Building Variant [$VariantTag]: $Title ($VersionName)" -ForegroundColor Magenta
    Write-Host "================================================================================" -ForegroundColor Magenta

    $vMain = Join-Path $stageDir "main_$VariantTag"
    $vOut  = Join-Path $stageDir "out_$VariantTag"
    New-Item -ItemType Directory -Force -Path $vMain, "$vOut\res_flat", "$vOut\gen", "$vOut\classes", "$vOut\dex" | Out-Null
    Copy-Item -Path (Join-Path $mainDir '*') -Destination $vMain -Recurse -Force

    $compatJavaPath = "$vMain\java\com\xreal\starhandxr\XrDeviceCompat.java"
    $compatContent  = [System.IO.File]::ReadAllText($compatJavaPath, [System.Text.Encoding]::UTF8)
    if ($BeamProSmooth) {
        if ($compatContent -notmatch 'IS_BEAM_PRO_SMOOTH_BUILD\s*=\s*false;') {
            throw "Failed to locate IS_BEAM_PRO_SMOOTH_BUILD = false; in XrDeviceCompat.java!"
        }
        $compatPatched = $compatContent -replace 'IS_BEAM_PRO_SMOOTH_BUILD\s*=\s*false;', 'IS_BEAM_PRO_SMOOTH_BUILD = true;'
        [System.IO.File]::WriteAllText($compatJavaPath, $compatPatched, (New-Object System.Text.UTF8Encoding($false)))
        Write-Host "  [Config] Enabled IS_BEAM_PRO_SMOOTH_BUILD = true & -DBEAM_PRO_EDITION=1" -ForegroundColor Yellow
    } else {
        Write-Host "  [Config] Flagship Full-Fidelity Build (IS_BEAM_PRO_SMOOTH_BUILD = false)" -ForegroundColor Green
    }

    Write-Host "=== [$VariantTag 1/6] Compiling Native C++17 OpenGL ES 3.0 Engine (libstarhand_mr.so, 16KB ELF Page-Aligned) ===" -ForegroundColor Cyan
    $cppSrc = "$vMain\cpp\starhand_mr.cpp"
    $outSo  = "$vMain\jniLibs\arm64-v8a\libstarhand_mr.so"
    $clangFlags = @('-std=c++17', '-O3', '-fPIC', '-shared', '-Wl,-z,max-page-size=16384', '-Wall', '-Wextra', '-Wno-unused-parameter')
    if ($BeamProSmooth) {
        $clangFlags += '-DBEAM_PRO_EDITION=1'
    }
    & $ndkClang @clangFlags $cppSrc -o $outSo -lGLESv3 -lEGL -ljnigraphics -landroid -llog -ldl -lm
    if ($LASTEXITCODE -ne 0) { throw "[$VariantTag] Native C++ compilation failed!" }

    Write-Host "=== [$VariantTag 1.5/6] Verifying 1:1 JNI Symbol Parity & Manifest Provider Authority Isolation ===" -ForegroundColor Cyan
    $manifestContent = [System.IO.File]::ReadAllText("$vMain\AndroidManifest.xml")
    if ($manifestContent -notmatch 'package\s*=\s*"([^"]+)"') {
        throw "[$VariantTag] Failed to parse package name from AndroidManifest.xml!"
    }
    $appPkgName = $Matches[1]
    $provAuthMatches = [regex]::Matches($manifestContent, '<provider\b[^>]*?android:authorities\s*=\s*"([^"]+)"')
    foreach ($pm in $provAuthMatches) {
        $authVal = $pm.Groups[1].Value
        if (-not $authVal.StartsWith("$appPkgName.")) {
            throw "[$VariantTag] Manifest Provider Authority Conflict Risk! '$authVal' MUST start with '$appPkgName.'!"
        }
    }
    Write-Host ("  [OK] Verified {0} ContentProvider authorities prefixed with '{1}.'" -f $provAuthMatches.Count, $appPkgName) -ForegroundColor Green

    $nativeJavaPath = "$vMain\java\com\xreal\starhandxr\StarHandNative.java"
    $nativeJavaContent = [System.IO.File]::ReadAllText($nativeJavaPath)
    $nativeMatches = [regex]::Matches($nativeJavaContent, 'public\s+static\s+native\s+[A-Za-z0-9_\[\]<>]+\s+([A-Za-z0-9_]+)\s*\(')
    if ($nativeMatches.Count -eq 0) {
        throw "[$VariantTag] JNI check failed: parsed 0 native declarations from StarHandNative.java!"
    }
    $nmRaw = & $llvmNm -D --defined-only $outSo
    if ($LASTEXITCODE -ne 0) { throw "[$VariantTag] llvm-nm failed to inspect $outSo!" }
    $exportedSyms = New-Object 'System.Collections.Generic.HashSet[string]'
    foreach ($line in $nmRaw) {
        if ($line -match '\s+T\s+(Java_com_xreal_starhandxr_StarHandNative_[A-Za-z0-9_]+)$') {
            [void]$exportedSyms.Add($Matches[1])
        }
    }
    $expectedSyms = New-Object 'System.Collections.Generic.HashSet[string]'
    $missingSyms = @()
    foreach ($m in $nativeMatches) {
        $mName = $m.Groups[1].Value
        $jniEscaped = $mName.Replace('_', '_1')
        $expectedSym = "Java_com_xreal_starhandxr_StarHandNative_$jniEscaped"
        [void]$expectedSyms.Add($expectedSym)
        if (-not $exportedSyms.Contains($expectedSym)) {
            $missingSyms += "$mName -> $expectedSym"
        }
    }
    $orphanSyms = @()
    foreach ($es in $exportedSyms) {
        if (-not $expectedSyms.Contains($es)) {
            $orphanSyms += $es
        }
    }
    if ($missingSyms.Count -gt 0 -or $orphanSyms.Count -gt 0) {
        throw ("[$VariantTag] JNI 1:1 Symbol Mismatch! Missing:`n  " + ($missingSyms -join "`n  ") + "`nOrphaned:`n  " + ($orphanSyms -join "`n  "))
    }
    Write-Host ("  [OK] Verified strict 1:1 parity for all {0} JNI methods in StarHandNative.java <-> libstarhand_mr.so!" -f $nativeMatches.Count) -ForegroundColor Green

    if ($SyncSoToProject) {
        Copy-Item -LiteralPath $outSo -Destination (Join-Path $mainDir 'jniLibs\arm64-v8a\libstarhand_mr.so') -Force
    }

    Write-Host "=== [$VariantTag 2/6] Compiling & Linking Android Resources ($appPkgName v$VersionName) ===" -ForegroundColor Cyan
    $flatZip = "$vOut\res_flat\compiled_res.zip"
    & $aapt2 compile --dir "$vMain\res" -o $flatZip
    if ($LASTEXITCODE -ne 0) { throw "[$VariantTag] aapt2 compile failed!" }

    $unsignedApk = "$vOut\unsigned.apk"
    & $aapt2 link -o $unsignedApk `
        -I $androidJar `
        --manifest "$vMain\AndroidManifest.xml" `
        --java "$vOut\gen" `
        --min-sdk-version 28 `
        --target-sdk-version 33 `
        --version-code 38 `
        --version-name $VersionName `
        --auto-add-overlay `
        -0 .so -0 .dat -0 .wav -0 .mp3 -0 .mp4 -0 .webp -0 .gz -0 .ply -0 .splat -0 .astc -0 .bin `
        $flatZip
    if ($LASTEXITCODE -ne 0) { throw "[$VariantTag] aapt2 link failed!" }

    Write-Host "=== [$VariantTag 3/6] Compiling Java Sources (JDK 17) ===" -ForegroundColor Cyan
    $javaFiles = @()
    $javaFiles += (Get-ChildItem "$vMain\java" -Recurse -Filter '*.java').FullName
    $javaFiles += (Get-ChildItem "$vOut\gen" -Recurse -Filter '*.java').FullName
    $javacArgs = "$vOut\javac_sources.txt"
    [System.IO.File]::WriteAllLines($javacArgs, $javaFiles, (New-Object System.Text.UTF8Encoding($false)))

    & $javac -encoding UTF-8 --release 17 -classpath $androidJar -d "$vOut\classes" "@$javacArgs"
    if ($LASTEXITCODE -ne 0) { throw "[$VariantTag] javac compilation failed!" }

    Write-Host "=== [$VariantTag 4/6] Merging DEX ($appPkgName + pure nrsdk_runtime.dex) ===" -ForegroundColor Cyan
    $classFiles = (Get-ChildItem "$vOut\classes" -Recurse -Filter '*.class').FullName
    $d8Inputs = @() + $classFiles + @("$stageDir\nrsdk_runtime.dex")
    $d8ArgFile = "$vOut\d8_inputs.txt"
    [System.IO.File]::WriteAllLines($d8ArgFile, $d8Inputs, (New-Object System.Text.UTF8Encoding($false)))

    & $java -cp $d8jar com.android.tools.r8.D8 --min-api 28 --lib $androidJar --output "$vOut\dex" "@$d8ArgFile"
    if ($LASTEXITCODE -ne 0) { throw "[$VariantTag] D8 DEX merge failed!" }

    Write-Host "=== [$VariantTag 5/6] Packaging Assets, Native arm64 Libraries & 16KB Zipaligning ===" -ForegroundColor Cyan
    & python $pyPack $unsignedApk "$vOut\dex" "$vMain\assets" "$vMain\jniLibs\arm64-v8a"
    if ($LASTEXITCODE -ne 0) { throw "[$VariantTag] Python ZIP packaging failed!" }

    $alignedApk = "$vOut\aligned.apk"
    & $zipalign -P 16 -f 4 $unsignedApk $alignedApk
    if ($LASTEXITCODE -ne 0) { throw "[$VariantTag] zipalign failed!" }
    & $zipalign -c -P 16 4 $alignedApk
    if ($LASTEXITCODE -ne 0) { throw "[$VariantTag] zipalign -c -P 16 4 verification failed!" }
    Write-Host "  [OK] Verified 16KB page-size alignment (zipalign -P 16) for uncompressed .so libraries!" -ForegroundColor Green

    Write-Host "=== [$VariantTag 6/6] Signing APK (v1 + v2 + v3) ===" -ForegroundColor Cyan
    $signedStageApk = "$vOut\$DistFileName"
    & $apksigner sign --ks $keystore --ks-key-alias androiddebugkey --ks-pass pass:android --key-pass pass:android --min-sdk-version 26 --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true --out $signedStageApk $alignedApk
    if ($LASTEXITCODE -ne 0) { throw "[$VariantTag] apksigner failed!" }
    & $apksigner verify $signedStageApk
    if ($LASTEXITCODE -ne 0) { throw "[$VariantTag] apksigner verify failed!" }
    Write-Host "  [OK] Verified APK Signature (v1 + v2 + v3)!" -ForegroundColor Green

    $distApk   = Join-Path $distDir $DistFileName
    $rootApk   = Join-Path $projRoot $CnFileName
    $parentApk = Join-Path (Split-Path -Parent $projRoot) $CnFileName

    Copy-Item -LiteralPath $signedStageApk -Destination $distApk -Force
    Copy-Item -LiteralPath $signedStageApk -Destination $rootApk -Force
    Copy-Item -LiteralPath $signedStageApk -Destination $parentApk -Force

    $localSha256 = (Get-FileHash -LiteralPath $distApk -Algorithm SHA256).Hash.ToLowerInvariant()
    $sizeMB = [math]::Round((Get-Item -LiteralPath $distApk).Length / 1MB, 2)
    Write-Host "[SUCCESS] Built [$VariantTag] Signed APK ($sizeMB MB) | SHA256: $localSha256" -ForegroundColor Green
    Write-Host "  -> $rootApk" -ForegroundColor Green
    Write-Host "  -> $distApk" -ForegroundColor Green

    return @{
        StageApk = $signedStageApk
        DistApk  = $distApk
        RootApk  = $rootApk
        Sha256   = $localSha256
        SizeMB   = $sizeMB
    }
}

$cnFullName = [regex]::Unescape('\u661f\u9645\u624b\u63a7\u5b87\u5b99XR-\u624b\u52bf\u5171\u5b58\u7248.apk')
$cnBeamName = [regex]::Unescape('\u661f\u9645\u624b\u63a7\u5b87\u5b99XR-BeamPro\u6d41\u7545\u4e13\u4eab\u7248.apk')

$resFull = Invoke-StarHandVariantBuild `
    -VariantTag 'full' `
    -Title 'Flagship Full-Effects Edition (Snapdragon 8 Gen 2 / 3 / Elite)' `
    -VersionName '8.5-NoFlare-OrigMoon-Full' `
    -BeamProSmooth $false `
    -DistFileName 'XREAL-StarHandUniverse-XR-v4.0-MR.apk' `
    -CnFileName $cnFullName `
    -SyncSoToProject $true

$resBeam = Invoke-StarHandVariantBuild `
    -VariantTag 'beampro' `
    -Title 'Dedicated XREAL Beam Pro Smooth Edition' `
    -VersionName '8.5-NoFlare-OrigMoon-BeamPro' `
    -BeamProSmooth $true `
    -DistFileName 'XREAL-StarHandUniverse-XR-BeamPro-Smooth.apk' `
    -CnFileName $cnBeamName `
    -SyncSoToProject $false

Write-Host "`n================================================================================" -ForegroundColor Green
Write-Host "ALL 2 EDITIONS BUILT & VERIFIED SUCCESSFULLY!" -ForegroundColor Green
Write-Host ("  1. [Flagship Full]   {0} ({1} MB)" -f $resFull.RootApk, $resFull.SizeMB) -ForegroundColor Green
Write-Host ("  2. [Beam Pro Smooth] {0} ({1} MB)" -f $resBeam.RootApk, $resBeam.SizeMB) -ForegroundColor Green
Write-Host "================================================================================" -ForegroundColor Green

if ($Install) {
    $chosen = if ($InstallVariant -eq 'beampro') { $resBeam } else { $resFull }
    Write-Host "=== Installing com.xreal.starhandxr [$InstallVariant] to USB-connected device via ADB ===" -ForegroundColor Cyan
    $devLines = & $adb devices | Where-Object { $_ -match '^(\S+)\s+device$' }
    # Strictly allow ONLY USB-wired serials (reject wireless IP:port / mDNS targets to protect battery!)
    $targetSerial = $null
    foreach ($dl in $devLines) {
        if ($dl -match '^(\S+)\s+device$') {
            $s = $Matches[1]
            if ($s -notmatch ':' -and $s -notmatch '^_adb') {
                $targetSerial = $s
                break
            }
        }
    }
    if (-not $targetSerial) {
        throw "No USB-wired ADB device found! (Wireless ADB is disabled by rule; please plug in USB to install.)"
    }
    Write-Host "  Target ADB Serial: $targetSerial" -ForegroundColor Cyan
    & $adb -s $targetSerial install -r $chosen.StageApk
    if ($LASTEXITCODE -ne 0) { throw "adb install failed!" }
    & $adb -s $targetSerial shell pm grant com.xreal.starhandxr android.permission.CAMERA 2>$null

    $pmPathOut = (& $adb -s $targetSerial shell pm path com.xreal.starhandxr | Out-String).Trim()
    if ($pmPathOut -notmatch 'package:(\S+)') {
        throw "Failed to resolve installed package path via pm path: $pmPathOut"
    }
    $remoteApkPath = $Matches[1]
    $remoteShaOut = (& $adb -s $targetSerial shell sha256sum "$remoteApkPath" | Out-String).Trim()
    $remoteSha256 = ($remoteShaOut -split '\s+')[0].ToLowerInvariant()
    Write-Host ("  Local  APK SHA256: {0}" -f $chosen.Sha256) -ForegroundColor Yellow
    Write-Host ("  Device APK SHA256: {0} ({1})" -f $remoteSha256, $remoteApkPath) -ForegroundColor Yellow
    if ($remoteSha256 -ne $chosen.Sha256) {
        throw "SHA256 MISMATCH! Installed APK on device does NOT match built artifact!"
    }
    Write-Host "  [OK] Verified 100% SHA256 match between built APK and installed device APK!" -ForegroundColor Green
}
