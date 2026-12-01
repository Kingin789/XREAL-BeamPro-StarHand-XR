# 🌌 XREAL StarHand Universe XR · 星际手控宇宙 XR

**Native 6DoF & Bare-Hand Tracking 3D Solar System, Lunar Surface, Spacecraft Launch & Tokyo Night MR Experience for XREAL Beam Pro & XREAL AR Glasses**  
**专为 XREAL Beam Pro 与全系 XREAL (Nreal) AR 眼镜打造的原生 6DoF + 裸手全手势星际宇宙混合现实（MR）应用**

[![Download Beam Pro APK](https://img.shields.io/badge/📥_一键直装下载-Beam_Pro_流畅专享完整版_APK_(70MB)-00D4FF?style=for-the-badge)](https://github.com/Kingin789/XREAL-BeamPro-StarHand-XR/releases/download/v8.5/XREAL-StarHandUniverse-XR-BeamPro-Smooth.apk)
[![Download Flagship APK](https://img.shields.io/badge/📥_一键直装下载-旗舰手机满血完整版_APK_(70MB)-7B61FF?style=for-the-badge)](https://github.com/Kingin789/XREAL-BeamPro-StarHand-XR/releases/download/v8.5/XREAL-StarHandUniverse-XR-v4.0-MR.apk)
[![XREAL Glasses](https://img.shields.io/badge/XREAL-Air_%7C_Air_2_Ultra_%7C_One_(X1)-FFB300?style=for-the-badge)](https://github.com/Kingin789/XREAL-BeamPro-StarHand-XR/releases/latest)
[![Languages](https://img.shields.io/badge/Languages-简_%7C_繁_%7C_EN_%7C_日本語_%7C_FR_%7C_한국어-2ECC71?style=for-the-badge)](#🌍-multi-language--feedback-tools--多国语言与真机诊断工具)

---

## 📥 Direct Standalone APK Download · 完整独立安装包一键直链下载（免编译、点开即装即玩）

每个 `.apk` 均已完整内置 **C++ 6DoF/裸手空间引擎 + 全套 4K 星球/月球/发射舱/东京模型贴图与音频 + Android v1/v2/v3 正式签名**，手机或 Beam Pro 浏览器点击下方链接即可直接下载安装，无需联网下载额外数据包：

- 🚀 **[点击直接下载：XREAL Beam Pro 流畅专享完整安装包 (`70.1 MB`)](https://github.com/Kingin789/XREAL-BeamPro-StarHand-XR/releases/download/v8.5/XREAL-StarHandUniverse-XR-BeamPro-Smooth.apk)**  
  *(Recommended for XREAL Beam Pro `X4000` / NebulaOS 2.0 — One-tap direct `.apk` installer)*
- ✨ **[点击直接下载：骁龙旗舰手机满血完整安装包 (`70.1 MB`)](https://github.com/Kingin789/XREAL-BeamPro-StarHand-XR/releases/download/v8.5/XREAL-StarHandUniverse-XR-v4.0-MR.apk)**  
  *(Recommended for Snapdragon 8 Gen 2 / 3 / Elite phones — One-tap direct `.apk` installer)*
- 📦 **[查看全部历史发行版 / View All Releases (`v8.5`)](https://github.com/Kingin789/XREAL-BeamPro-StarHand-XR/releases/latest)**

提供两个针对不同主机硬件深度调优的独立签名版本（支持 Android 14 / 15 / 16 及 16KB 内存页）：

| 版本 / Edition | 适用设备 / Target Device | 说明 / Highlights |
| :--- | :--- | :--- |
| **🚀 Beam Pro 流畅专享版**<br>`星际手控宇宙XR-BeamPro流畅专享版.apk`<br>(`XREAL-StarHandUniverse-XR-BeamPro-Smooth.apk`) | **XREAL Beam Pro (`X4000` / NebulaOS 2.0)** | 针对骁龙空间计算平台（SM6450）专项调优，原生 `Presentation` 物理眼镜分流（防 Sys2038 遮挡与断连），真 6DoF + 裸手追踪稳定流畅 |
| **✨ 旗舰手机满血版**<br>`星际手控宇宙XR-手势共存版.apk`<br>(`XREAL-StarHandUniverse-XR-v4.0-MR.apk`) | **骁龙 8 Gen 2 / 8 Gen 3 / 8 Elite 旗舰手机**<br>（一加 13、三星 S 系列/Flip6 等 DP 直连手机） | 开启 4x MSAA 超采样抗锯齿与完整高阶体积云细节，自动兼容移植版 NebulaOS、旧版手机 Nebula 与无 Nebula 纯 DP 直连模式 |

---

## 👓 Hardware Compatibility · 全设备与全系眼镜兼容矩阵

### Supported AR Glasses · 支持的 XREAL (Nreal) 眼镜
- **XREAL Air 2 Ultra**：完整支持 **原生双目 6DoF 空间定位 + 26 关节裸手 3D 手势追踪**
- **XREAL One / XREAL One Pro / XREAL 1S（内置 X1 空间芯片）**：原生自适应 60Hz / 90Hz / 120Hz，自动避让旧版 MCU 锁死，即插即玩支持 3840×1080 全宽 3D SBS / 1920×1080 半宽 3D / 2D 空间单屏切换
- **XREAL Air / XREAL Air 2 / XREAL Air 2 Pro**：支持高帧率 3DoF / 6DoF（配合 Beam Pro）、手机多点盲操触控台与蓝牙手柄漫游

### Supported Host Devices · 支持的主机与手机
1. **XREAL Beam Pro（正牌 NebulaOS 2.0 / Android 14）**：主屏运行伴侣操控台 + 物理眼镜屏独立 `Presentation` 双屏异显，完美保留 6DoF SLAM 与裸手手势。
2. **安装移植版 NebulaOS（`com.xreal.evapro.nebula`）的骁龙旗舰手机**：智能分流外接物理屏并自动注入 Hexagon ADSP/CDSP 路径。
3. **三星 Galaxy S 系列 / Z Flip 系列等直连 DP 手机**：无独立副屏时自动启用同屏镜像直渲兜底模式；无眼镜打开时自动进入触屏 3D 星系沙盒。
4. **蓝牙 / 有线游戏手柄支持**：外接眼镜状态下彻底隔离手机陀螺仪干扰，右摇杆视角转向与眼镜 6DoF 头部姿态解耦，左摇杆自由空间漫游。

---

## 🪐 5 Major Spatial XR Scenes · 五大沉浸式 3D 空间场景

1. **☀️ 3D 写实太阳系悬浮沙盒（Solar System Sandbox）**
   - 零辅助蓝线纯净光学透视，太阳、八大行星、冥王星、潮汐锁定月球、土星卡西尼冰晶环与小行星带真实悬浮于房间空气中，支持牛顿引力彗星弹射与流星风暴。
2. **🌕 静海月表沉浸仰望（Mare Tranquillitatis Lunar Surface）**
   - 支持坐姿/躺姿自适应地平线归中，抬头仰望 2400 颗深空繁星、银河暗尘埃裂隙与高悬天际的 4K 蔚蓝地球；支持一键切换 **【⚡ 初始省电（4万面）】** 与 **【🌕 松软高精（67万面 + 4K 阴影）】** 及外部 `.ply` / `.splat` **3D Gaussian Splatting (3DGS)** 场景导入！
3. **🪐 星球微距详细模式（Interactive 4K Globe Detail）**
   - 无边框科幻遥测数据面板 + 隔空滑动选星轮盘，伸出裸手轻触星球表面即可像拨动真实地球仪一样自由旋转观察。
4. **🚀 地球巨构发射座舱（Reclined Spacecraft Launch Cockpit）**
   - 第一人称飞船驾驶舱，裸手或触控依次确认 3 枚起飞前检查按键后同步点火升空，穿越云层直抵外太空俯瞰地球。
5. **🗼 东京夜景 6DoF 立体沙盘（Tokyo Night 6DoF Diorama）**
   - 立体城市建筑群与东京塔微缩夜景沙盘，支持 6DoF 走近俯瞰与裸手穿行交互。

---

## 🖐 Bare-Hand 3D Gestures · 裸手 3D 空间手势操作（XREAL Air 2 Ultra / Beam Pro）

将双手自然伸至眼镜前方 `35cm ~ 75cm` 视野内即可直接交互（视野下方 1/4 设有躺看防误触静息区）：

| 手势 / Gesture | 动作说明 / How to Trigger | 空间效果 / Spatial Action |
| :--- | :--- | :--- |
| **🎯 隔空指向点击** | 拇指 + 食指 **短捏即松** | 点选锁定任意星球/空间按钮；再次捏合或双击进入行星环绕微距特写；单击月球直接降临月表 |
| **🤏 近距抓移 / 远距旋转** | 拇指 + 食指 **捏住拖动** | 近处可将整个 3D 太阳系自由摆放到空中任意位置；远处拖动可 360° 旋转俯仰星系 |
| **🤏🤏 双手捏合缩放扭转** | 双手同时拇指 + 食指捏合 | 双手拉开/合拢无级缩放星系大小，双手扭转倾斜黄道面 |
| **✊ 握拳引力坍缩** | 五指握拳保持约 `0.45s` | 万有引力坍缩，将所有行星温柔聚拢收纳至掌心 |
| **🖐 张开手掌展开** | 从收拢状态自然张开五指 | 解除引力坍缩，平滑展开完整太阳系 |
| **✌️ V 字剪刀手** | 食指 + 中指比 `V` 保持 `0.4s` | 一键启动/解除【九星连珠 · 行星相位对齐】 |
| **👋 隔空左右挥手** | 张开手掌向左/右轻挥 | 顺滑切换上一颗 / 下一颗锁定星球 |
| **☝️ 食指星尘与引力彗星** | 伸直单食指划动并轻挥 | 指尖留存金色星尘轨迹，挥指发射受真实太阳引力弯曲的动态双尾彗星 |
| **👌 中指 + 拇指轻捏** | 中指尖与拇指尖轻碰 | 循环切换宇宙公转时间倍速 |
| **👍 竖大拇指归中** | 竖起大拇指保持 `0.45s` | 按当前坐姿或躺姿视线正前方重新召唤归中 |

---

## 🌍 Multi-Language & Feedback Tools · 多国语言与真机诊断工具

- **6 种语言实时热切换（6 Languages Built-in）**：
  - 简体中文 · 繁體中文 · English · 日本語 · Français · 한국어（手机操控台与眼镜内 3D 全息 UI 同步实时切换）
- **零 ADB 真机反馈工具**：
  - **📋 复制日志（Copy Diag Log）**：一键采集机型、DisplayManager 屏幕路由、USB VID/PID、Nebula/DSP 路径与 Native 6DoF 状态至剪贴板，方便快速排查问题。
  - **📸 截图存相册（Save Screenshot）**：一键截取眼镜 3D 画面或操控台自动存入系统相册。

---

## 🛠️ Build from Source · 源码一键编译说明

环境要求：Windows 10/11 PowerShell、Android SDK (`platforms/android-36`, `build-tools/36.0.0`, `ndk/28.2.13676358`)、JDK 17（Android Studio JBR）与 Python 3。

```powershell
# 一键同时编译并校验【旗舰满血版】与【Beam Pro 流畅专享版】双 APK（含 16KB 页对齐与 v1+v2+v3 签名）
powershell -ExecutionPolicy Bypass -File .\build_apk.ps1
```

---

## 🔑 Keywords / Search Tags

`XREAL` · `XREAL Beam Pro` · `Beam Pro` · `XREAL Air` · `XREAL Air 2` · `XREAL Air 2 Pro` · `XREAL Air 2 Ultra` · `XREAL One` · `XREAL One Pro` · `XREAL 1S` · `Nreal` · `NebulaOS` · `NRSDK` · `AR Glasses` · `6DoF` · `Hand Tracking` · `Bare-Hand Gesture` · `Mixed Reality` · `3DGS` · `Gaussian Splatting` · `Solar System XR` · `星际手控宇宙`
