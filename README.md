# NativeRDP — optimized FreeRDP for Intel MacBook and macOS Ventura

A reproducible, patched FreeRDP SDL3 build for older Intel Macs, especially the **12-inch Retina MacBook (2017) running macOS 13 Ventura**. It started as a personal Windows Remote Desktop / cloud desktop setup, where the stock client felt slow and scrolling and Retina rendering needed work. This is not a new graphical RDP client or an official FreeRDP release.

**[Download the latest prebuilt release](https://github.com/sleepyquq/freerdp-ventura-build/releases/latest)** · [Installation and profile setup](deploy/README.md)

## What this build improves

- Native 2304 × 1440 Retina rendering, remote desktop scaling and macOS vertical sync.
- Apple VideoToolbox H.264 decoding, AVC444 conversion and frame rendering optimizations, plus experimental RDP UDP transport.
- More natural macOS trackpad scrolling, momentum and cursor handling.
- Bidirectional text and file clipboard, and pasting Mac screenshots into Windows programs.
- A reproducible GitHub Actions build, with source patches kept in this repository.

The v1.2.0 client was tested on one Intel Ventura MacBook with a Windows host: display, trackpad, cursor and audio worked, and bidirectional PDF/PNG file transfers passed content-integrity checks. Hardware decoding, UDP, performance and display scaling depend on the host and session. Other Mac models, Apple Silicon and a fresh-system one-step installation have not been validated by this test.

## Compared with other clients

This project started on a 12-inch MacBook because its owner was not happy with Windows App there. FreeRDP was the
next try, but it left blocks of old pictures on the screen and scrolled badly. The patches here came from that.

| | This build | FreeRDP 3.35.0 without the patches | Microsoft Windows App |
|---|---|---|---|
| macOS 13 on Intel | Yes, prebuilt | Yes, if you build it | [Version 11.4.6 requires macOS 15](https://apps.apple.com/us/app/windows-app/id1295203466?mt=12). An older version on macOS 13 [keeps working without updates](https://learn.microsoft.com/en-us/windows-app/whats-new?tabs=macos). |
| How to use it | Command line, or the optional launcher | Command line | Graphical, with saved PCs, Azure Virtual Desktop and Windows 365 |
| Support | Personal project, tested on one Mac | FreeRDP project | Microsoft |
| UDP | Yes, experimental | Needs the build option `WITH_RDPEUDP`, off by default | Turned on in version 11.3.3, but the connection stayed on TCP with the tested host |
| Picture updates | The window only shows finished updates | The window can read an update that is still being drawn | Not tested |
| Vertical sync on macOS | On | Not requested | Not tested |
| Trackpad momentum | On | Off, the default of SDL. `SDL_MAC_SCROLL_MOMENTUM=1` turns it on. | Not tested |
| Paste a Mac screenshot as a picture | Yes | Needs the build option `WINPR_UTILS_IMAGE_PNG`, off by default | Not tested |

**Which one to use:** Windows App is the simpler choice on a Mac that runs its current version. This build is for
Macs that cannot. The 12-inch MacBook is one of them: it is not on Apple's list for [macOS 14](https://support.apple.com/en-us/105113).

### Measurements

An early build of this project against a later one, on the 12-inch MacBook (Core m3, 2304 × 1440, AVC444, UDP),
with the same generated scene of scrolling comments at 30 frames per second:

| | Early build `e263de5` | Later build `8673001` |
|---|---:|---:|
| AVC444 conversion, average | 15.1 ms | 2.9 ms |
| H.264 decoding, average | 14.6 ms | 10.6 ms |
| Client CPU, 100% is one logical core | 117% | 93% |
| Frames the host sent | 26.0 per second | 29.6 per second |
| Resident memory at the end of the test | 247 MiB | 194 MiB |

Each column is one run with the default settings of that build. The power and temperature of the processor did not
drop. The early build already had several of the patches below, so this is **not** a comparison with unpatched FreeRDP.
The [first](https://github.com/sleepyquq/freerdp-ventura-build/issues/1#issuecomment-8061677239)
and the [later](https://github.com/sleepyquq/freerdp-ventura-build/issues/1#issuecomment-8064528913) results have the details, in Chinese.

Against unpatched FreeRDP there is one synthetic test, without a real connection: when the window was made to draw in the
middle of an update, the unpatched code [showed a mixed picture](https://github.com/sleepyquq/freerdp-ventura-build/issues/1) in 100 of 100 tries, the patched code in none.

**Windows App 11.3.3** was recorded on the same MacBook on 25 December 2026, during ordinary use, with a remote
desktop of mostly 2880 × 1800 over TCP:

| | Client CPU, average | Resident memory | Frames the host sent | Round trip |
|---|---:|---:|---:|---:|
| About 64 seconds, on mains power | 29% | 357 MiB | not recorded | not recorded |
| About 50 seconds, on battery | 31% | not recorded | 31.4 per second | 6 to 11 ms |
| Reconnected with UDP turned on, stayed on TCP | not recorded | not recorded | 30.0 per second | 30 ms on average |

Do not compare these numbers with the table above: the work, the number of pixels and the connection were all
different. They do not show that this build is faster or uses less CPU than Windows App. The three clients have not been
measured under the same conditions yet. [Issue 6](https://github.com/sleepyquq/freerdp-ventura-build/issues/6) has all
records and a plan for that test, in Chinese.

## Choose your setup

- **Use the general FreeRDP build:** follow the build workflow and SDL command-line instructions below. This does not require the personal launcher or AWDL service.
- **Use the NativeRDP deployment package:** follow the [one-step deployment guide](deploy/README.md) and prepare your own profile file. This personalized launcher expects Tailscale and uses the macOS Keychain. The AWDL helper can affect AirDrop and other nearby-device features. The public package contains no personal profiles or passwords.

## Build and run FreeRDP

This repository builds FreeRDP 3.35.0 using its upstream macOS bundler on GitHub Actions. The source commit is pinned in the workflow. The target is x86-64 and macOS 13.0. The build includes SDL3, Apple VideoToolbox H.264 and experimental RDP UDP multitransport. The build is a local, ad-hoc-signed command-line distribution.

Run the workflow manually and download the artifact. The build checks architecture, deployment target, library dependencies and the compile-time configuration. A successful CI build does not establish that a particular Windows host accepts 160% DPI or that a particular session uses UDP or the hardware decoder.

For a native 2304 × 1440 Retina panel, select the 1152 × 720 HiDPI macOS mode, and start the packaged SDL client with these options for a single display:

```sh
./FreeRDP.app/Contents/MacOS/sdl3-freerdp /v:HOST /f /size:2304x1440 /scale-desktop:160 /scale-device:100 /multitransport:udp
```

The executable name is recorded in the packaged README. Windows can quantize requested scale percentages to supported values. Device scale factor is independent of desktop scale factor. Passwords should be entered at the client's prompt.

The optional `scripts/native-rdp` launcher can be placed beside the extracted `FreeRDP.app`. Run `bash native-rdp --show` to verify the available display mode without changing it. Run `bash native-rdp HOST` to request 160% scaling, automatically switch to the native HiDPI display mode, and restore the previous mode when the client exits. Use `RDP_SCALE=150 bash native-rdp HOST` for a standard scale percentage.

## Performance patches

`scripts/apply-patches.sh` applies these to the pinned FreeRDP source, in order. They keep AVC444, the resolution and the scaling, and add no sound latency.

| Patch | What it changes |
|---|---|
| `scripts/frame-snapshot.patch` | The UI only sees finished desktop updates. This is the baseline. |
| `freerdp/10-perf-stats` | Optional timing summary, off by default. |
| `freerdp/20-avc444-avx2` | AVX2 versions of the AVC444 merge and the YUV to RGB conversion. The SSE4.1 versions used slow non-temporal masked stores. The output is identical byte for byte. |
| `freerdp/30-avc444-convert-once` | A frame with a luma and a chroma picture is converted to RGB once instead of twice. |
| `freerdp/40-sdl-frame-exchange` | Two desktop copies, so the UI uploads and presents without blocking the decoder. Updates far apart are uploaded separately. A 1:1 window skips one full screen render pass. |
| `freerdp/50-videotoolbox-nv12-option` | Can take the decoder's NV12 output without a conversion to I420. |
| `freerdp/60-graphics-thread` | Pictures are decoded on their own thread. Before, sound packets waited behind them on the thread all dynamic channels share. An error there ends the session at once. |
| `freerdp/70-avc444-regions` | A server describes an update by up to thousands of rectangles, for example under scrolling text. They are joined first, then merged and converted in one pass by a few threads. Narrow blocks no longer use the slow masked stores. |
| `freerdp/80-decoder-pool-and-queue-stats` | Objects the decoder autoreleases are freed after each picture. The statistics show the graphics queue and the pieces of each update, the log shows I420 or NV12. |
| `freerdp/90-nv12-default-and-memory-stats` | NV12 is the default, `FREERDP_VT_NV12=0` goes back to I420. The statistics show the footprint and what malloc uses and holds. |
| `freerdp/95-mac-vertical-sync` | New frames wait for the display on macOS. Before, they could replace the old one halfway down the screen, and images looked stretched while scrolling. `SDL_RENDER_VSYNC=0` turns it off. |
| `freerdp/96-mac-clipboard-images` | A screenshot, or a single image file copied in the Finder, can be pasted into Windows programs as a picture. The names of copied files are no longer offered as text. |
| `sdl/10-metal-staging-pool` | SDL's Metal renderer places the texture updates of a frame in one of at most two reused staging buffers. |
| `sdl/20-mac-precise-scroll` | On macOS, converts AppKit precise scroll deltas into fractional RDP notches. Discrete mouse wheels retain upstream behavior. |
| `sdl/30-mac-native-scroll` | Turns on the momentum of macOS, which SDL turns off by default, keeps a mostly straight gesture on its axis, and stops the momentum when Control, Option or Command is pressed. |
| `sdl/40-mac-cursor` | Brings the remote cursor back after the Dock or another program replaced it with its own arrow. |
| `sdl/50-mac-clipboard-poll` | What is copied while the window is active, like a screenshot, is noticed within half a second and not only when the window is activated again. |

Trackpad gestures keep the distance, acceleration and momentum macOS gives them. 80 local points make
one RDP wheel notch, 100 pixels in a typical Chromium window, so that at 160% on a 2x display a page
moves as far as in a local one. Set `NATIVERDP_SCROLL_POINTS_PER_NOTCH` to a number from 20 through 400
before launch for another distance, larger values scroll less. `SDL_MAC_SCROLL_MOMENTUM=0` turns the
momentum off again. Windows applications that only scroll by whole notches still move in steps.

To see what a gesture consists of, set `NATIVERDP_SCROLL_TRACE` to the absolute path of a file. It gets the
time, phase, distance and notches of the first 4000 scroll events, and nothing about the pointer,
windows or keys.

Text, files, folders and pictures can be copied in both directions. Windows programs that cannot paste files
of a remote clipboard, like many chats, still accept pictures: copy other files to a folder first. Files copied
in Windows are downloaded when they are pasted in the Finder. macOS may ask once whether the client can read
files on the desktop or in the documents folder.

Always install a complete package. An installed client whose SDL library alone was replaced showed only
the top left part of the desktop.

Run the workflow with the variant `candidate` for all patches, or `baseline` for the snapshot with the timing summary only. The candidate build runs `tests/run.sh` first and publishes nothing if a test fails. The dependencies are kept between builds, so only the first build after a change to them takes about 20 minutes.

`verify/verify-mac.sh` in the package checks the decoder and the conversion of the Mac it runs on, without a connection: every picture of a clip has to equal that of the unpatched version, with I420 and with NV12.

To compare both on a Mac, set `FREERDP_PERF_STATS` to a file. Every 10 seconds the client appends counts and percentiles of the decoding, conversion, upload, present and sound times with the CPU usage of the process. It never writes addresses, accounts, pictures or sound. The launcher passes its environment on to the client:

```sh
FREERDP_PERF_STATS="$HOME/Library/Logs/freerdp-perf.txt" /Applications/NativeRDP.app/Contents/MacOS/NativeRDP
```

Upstream: https://github.com/FreeRDP/FreeRDP

## Optional AWDL session guard

[Setup, checks and rollback](awdl/README.md) for the NativeRDP app bundle on Intel Ventura. This system-wide helper temporarily disables Apple Wireless Direct Link while the bundled FreeRDP client runs. AirDrop and other nearby-device features may be interrupted. The regular FreeRDP build does not install it.
