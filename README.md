# AirLens

**English** · [简体中文](README.zh-CN.md)

Use your Android phone as a wireless webcam on Windows 11. Open AirLens on the phone, then select it in your video app. The phone and PC must be on the same local network.

[Download the latest release](https://github.com/jevnia/AirLens/releases/latest) · [Preview and diagnostics (中文)](docs/Preview.md) · [Test results (中文)](docs/Latency.md) · [MIT license](LICENSE)

## Quick start

1. Download `AirLens-Setup.exe`, `AirLens.apk`, and `SHA256SUMS.txt` from [GitHub Releases](https://github.com/jevnia/AirLens/releases/latest). The Windows installer is unsigned. Compare the downloaded files with `SHA256SUMS.txt` on the release page.
2. On Windows 11 x64, run `AirLens-Setup.exe`. Installation and upgrades require administrator approval. The installer includes the Media Foundation camera, Control Center, direct preview, and uninstaller.
3. On Android 8.0 or later, install `AirLens.apk`, allow camera access, and keep AirLens open and unlocked for the first connection.
4. Select **AirLens** in a compatible Windows app and start video. Windows adds a localized virtual camera suffix. Check the computer name and source IP on the phone, then tap **Allow and remember** (允许并记住).

The driver handles discovery, authentication, and reconnection. You can close Control Center and start the camera directly from other apps. No USB cable, Docker container, or separate discovery service is required. AirLens streams video only and supports one independent stream at a time.

## Language

The Android app and Windows Control Center follow the system language by default. Chinese systems use Simplified Chinese. Other systems use English. Choose **English** or **简体中文** from the top bar on either device to override its setting. Select **System default** on Android or **System** on Windows to reset it.

The Windows installer, uninstaller, and standalone preview use the Windows preference at launch. Changing the interface language does not require pairing again.

## Pairing and switching phones

One Windows camera is bound to one phone. Listing cameras alone does not initiate pairing. An app that starts a preview when you select the camera will request frames and trigger pairing.

- **Multiple phones nearby** — On the intended phone, open **Devices → Use this phone** (授权设备 → 选择此手机), then start video within 60 seconds.
- **Expired prompt** — The prompt closes after about 44 seconds. Stop the stream, select the phone again, and retry. After a rejection or revocation, allow a new request under **Devices → Blocked** before retrying.
- **Phone offline** — The driver looks for the bound device even if its IP changes. It will not switch to another phone automatically.
- **Replace the phone** — Stop video, open **Devices → Unbind** (设备管理 → 解除绑定) in Control Center, or run `SystemCamera.exe forget` from the installation directory. If the old phone is offline, revoke the PC on that phone separately.
- **No camera in an app** — Check the Windows camera privacy settings, including desktop app access. Some apps filter out virtual cameras. Stop any exclusive preview before trying a second app.

## Screen-off streaming

An authorized stream starts a camera foreground service on Android. You can return to the home screen or lock the phone. The on-demand service stays available for about 90 seconds after disconnection. For longer standby, enable continuous background streaming on the phone. Stop it from the notification.

Some devices require notification permission or a per-app battery optimization exception. Reopen AirLens if Android ends the process or the phone restarts.

## Video formats and orientation

Media Foundation exposes eight sizes at 15, 24, or 30 fps. Available modes depend on the receiving app, phone, and network.

| Orientation | Full frame | Widescreen with padding |
| --- | --- | --- |
| Landscape | 1440 × 1080 | 1280 × 720, 1920 × 1080, 3840 × 2160 |
| Portrait | 1080 × 1440, 2160 × 2880 | 720 × 1280, 1080 × 1920 |

At 1× zoom, AirLens preserves the full field of view. The phone rotates the image before hardware encoding and pads it to fit the requested format. For example, 1080 × 1920 contains a centered 1080 × 1440 image with 240 pixels above and below. Select a matching 4∶3 or 3∶4 format to avoid padding.

New installations default to 0°. Choose **Auto-follow** (自动跟随) to use the phone's orientation sensor, or select 0°, 90°, 180°, or 270°. Rotation during streaming keeps the negotiated size and frame rate. The Windows driver delivers upright NV12 frames. Apps that expose the standard Roll control can also set rotation.

## Control Center

Search for AirLens in the Start menu or run `C:\Program Files\AirLens\AirLens-Control.exe`. The default preview uses the Windows system camera. After pairing, use direct preview to compare the phone stream with the driver output. Direct preview occupies the stream exclusively.

| Control | Behavior |
| --- | --- |
| Zoom | Integer focal length in millimeters, mapped to the phone's digital zoom range |
| Focus | Automatic or manual distance in millimeters when the lens supports it |
| Exposure | An integer n represents 2ⁿ seconds. For example, −7 is 1/128 s |
| Exposure compensation | Camera2 compensation steps, available during automatic exposure |
| White balance | Automatic and device-supported lighting presets |

The driver queries the active lens for supported ranges and modes. The controls visible in each video app may differ. At 1080p30 you can choose quality, balanced, or low-latency mode. Control Center can reset statistics and export a diagnostic report.

## Network and trust

Pair on a trusted LAN. UDP port 18882 handles discovery. The phone listens on TCP port 18881 for separate TLS 1.2 video and control connections. Video uses H.264 with AirLens framing. Windows does not need an inbound listening port. Do not expose the phone's ports to the internet.

Windows pins the phone certificate on first use. Android Keystore holds the server key, and Windows CNG holds the non-exportable machine signing key. Pairing authorizes the computer's interactive users and camera service. Each request signs a one-time challenge bound to the source IP, server certificate, and request path. The client renews the stream every 15 seconds. The phone disconnects a stream after 60 seconds without renewal.

## Uninstall

Stop video and close Control Center. In **Windows Settings → Apps → Installed apps**, find AirLens and select **Uninstall**. You can also run `AirLens-Uninstall.exe` from the install directory. Keep `SystemCamera.exe` in place until uninstall completes. It manages device registration and removal.

Uninstalling removes the Windows camera, app files, shortcuts, local binding, and machine identity. Windows may defer removal of locked files until restart. The phone app remains installed. Revoke the old PC record on the phone and approve the new identity if you reinstall.

## Build from source

Use Windows 11 x64 with PowerShell 7, JDK 17, Android SDK Platform 35 and Build Tools 35.0.0, Zig 0.13, .NET Framework 4.8, .NET 10 SDK, and the Visual Studio x64 C++ toolchain with Windows SDK. Control Center uses Avalonia and Native AOT.

Set `ANDROID_HOME` or `ANDROID_SDK_ROOT`, or supply `-Sdk` to Android-related scripts. Put Zig on PATH or set `ZIG_EXE` to the executable. From the repository root, run the following commands.

```powershell
./android.ps1
./build.ps1
./build.ps1 -Engine
./build.ps1 -Preview
./package.ps1
./release.ps1
```

The first local Android build creates signing material in the ignored `state/` directory. Keep an offline backup. A locally signed APK cannot update a release signed with a different key. Use `./android.ps1 -Unsigned` to build without signing.

### Tests

```powershell
# Offline tests
./test-authority.ps1
./test-geometry.ps1
./ci/test-windows.ps1
```

Run the Windows package checks after building the installer. With a paired, idle phone, run `./build.ps1 -Probe` followed by `./test.ps1 -AutoOnly`. To test first use without replacing your saved binding, run `./build.ps1 -FirstUse` and `./build/FirstUse.exe`. Confirm the temporary computer name ending in `-TEST` on the phone. The test uses an in-memory binding and removes its temporary authorization on completion.

## Publishing

Push the version commit to `main`, then push a tag such as `v1.0.0` pointing to that commit. Update the Android manifest, Windows resource file, Control Center project and manifest, installer metadata, and driver filename together. Increment Android's `versionCode` for every release.

The [release workflow](.github/workflows/release.yml) checks tag ancestry and versions, tests the source, builds unsigned packages, and signs the APK in the restricted `release` environment. The signing step needs `ANDROID_KEYSTORE_BASE64`, `ANDROID_KEYSTORE_PASSWORD`, and `ANDROID_KEY_ALIAS`. It verifies the release certificate and the embedded uninstaller before publishing only `AirLens-Setup.exe`, `AirLens.apk`, and `SHA256SUMS.txt`. A rerun can finish an incomplete draft and skips an already published release.
