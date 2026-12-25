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
| `freerdp/60-graphics-thread` | Pictures are decoded on their own thread. Before, sound packets waited behind them on the thread all dynamic channels share. |
| `freerdp/70-avc444-regions` | A server describes an update by up to thousands of rectangles, for example under scrolling text. They are joined first, then merged and converted in one pass by a few threads. Narrow blocks no longer use the slow masked stores. |
| `freerdp/80-decoder-pool-and-queue-stats` | Objects the decoder autoreleases are freed after each picture. The statistics show the graphics queue and the pieces of each update, the log shows I420 or NV12. |
| `freerdp/90-nv12-default-and-memory-stats` | NV12 is the default, `FREERDP_VT_NV12=0` goes back to I420. The statistics show the footprint and what malloc uses and holds. |
| `sdl/10-metal-staging-pool` | SDL's Metal renderer places the texture updates of a frame in one of at most two reused staging buffers. |
| `sdl/20-mac-precise-scroll` | On macOS, converts AppKit precise scroll deltas into fractional RDP notches. Discrete mouse wheels retain upstream behavior. |
| `sdl/30-mac-adaptive-scroll` | Adds a bounded speed-sensitive gain during contact, preserves native momentum, and resets on new gestures and cancellation. |

The adaptive trackpad patch uses 60 local display points per RDP wheel notch
at the low-speed gain of 1.0. The gain increases smoothly up to 1.45 as the
delta-derived velocity rises from 150 to 1200 points/second. It uses AppKit's
own decaying momentum events with the preceding gesture gain, without
synthesizing momentum. A new gesture, inactivity, reversal or cancellation
resets the curve. Set `NATIVERDP_SCROLL_POINTS_PER_NOTCH` to a number from 20
through 400 before launch to tune the base distance. Larger values scroll
less. Windows application wheel handling and remote DPI affect the result.
The isolated SDL workflow builds the pinned SDL revision with the Metal and
trackpad patches for existing candidate clients.

Run the workflow with the variant `candidate` for all patches, or `baseline` for the snapshot with the timing summary only. The candidate build runs `tests/run.sh` first and publishes nothing if a test fails. The dependencies are kept between builds, so only the first build after a change to them takes about 20 minutes.

`verify/verify-mac.sh` in the package checks the decoder and the conversion of the Mac it runs on, without a connection: every picture of a clip has to equal that of the unpatched version, with I420 and with NV12.

To compare both on a Mac, set `FREERDP_PERF_STATS` to a file. Every 10 seconds the client appends counts and percentiles of the decoding, conversion, upload, present and sound times with the CPU usage of the process. It never writes addresses, accounts, pictures or sound. The launcher passes its environment on to the client:

```sh
FREERDP_PERF_STATS="$HOME/Library/Logs/freerdp-perf.txt" /Applications/NativeRDP.app/Contents/MacOS/NativeRDP
```

Upstream: https://github.com/FreeRDP/FreeRDP

## Optional AWDL session guard

[Setup, checks and rollback](awdl/README.md) for the NativeRDP app bundle on Intel Ventura. This system-wide helper temporarily disables Apple Wireless Direct Link while the bundled FreeRDP client runs. AirDrop and other nearby-device features may be interrupted. The regular FreeRDP build does not install it.
