# FreeRDP for Intel macOS Ventura

For the integrated client, launcher, profile import and AWDL service, see
[one-step deployment](deploy/README.md). Prebuilt deployment archives are
available on the repository's Releases page.

This repository builds FreeRDP 3.35.0 using its upstream macOS bundler on GitHub Actions. The source commit is pinned in the workflow. The target is x86-64 and macOS 13.0. The build includes SDL3, Apple VideoToolbox H.264 and experimental RDP UDP multitransport. The build is a local, ad-hoc-signed command-line distribution.

Run the workflow manually and download the artifact. The build checks architecture, deployment target, library dependencies and the compile-time configuration. A successful CI build does not establish that a particular Windows host accepts 160% DPI or that a particular session uses UDP or the hardware decoder.

For a native 2304 × 1440 Retina panel, select the 1152 × 720 HiDPI macOS mode, and start the packaged SDL client with these options for a single display:

```sh
./FreeRDP.app/Contents/MacOS/sdl3-freerdp /v:HOST /f /size:2304x1440 /scale-desktop:160 /scale-device:100 /multitransport:udp
```

The executable name is recorded in the packaged README. Windows can quantize requested scale percentages to supported values. Device scale factor is independent of desktop scale factor. Passwords should be entered at the client's prompt.

The optional `scripts/native-rdp` launcher can be placed beside the extracted `FreeRDP.app`. Run `bash native-rdp --show` to verify the available display mode without changing it. Run `bash native-rdp HOST` to request 160% scaling, automatically switch to the native HiDPI display mode, and restore the previous mode when the client exits. Use `RDP_SCALE=150 bash native-rdp HOST` for a standard scale percentage.

Upstream: https://github.com/FreeRDP/FreeRDP

## Optional AWDL session guard

[Setup, checks and rollback](awdl/README.md) for the NativeRDP app bundle on Intel Ventura. This system-wide helper temporarily disables Apple Wireless Direct Link while the bundled FreeRDP client runs. AirDrop and other nearby-device features may be interrupted. The regular FreeRDP build does not install it.
