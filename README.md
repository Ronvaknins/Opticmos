# Opticmos

[![Windows build](https://github.com/Ronvaknins/Opticmos/actions/workflows/windows.yml/badge.svg)](https://github.com/Ronvaknins/Opticmos/actions/workflows/windows.yml)
[![License: GPL v3 or later](https://img.shields.io/badge/license-GPL--3.0--or--later-blue)](LICENSE)

**Open-source multi-channel ingest recorder for Windows.** Opticmos captures many
video inputs at once (Blackmagic DeckLink cards, and SRT, RTSP, RTMP, UDP and HLS
streams) and records each of them to broadcast and editing formats, encoding on
the GPU. Every channel has a live preview, audio meters, a timer and its own record key.

[**Download**](https://github.com/Ronvaknins/Opticmos/releases/latest) ·
[Website](https://ronvaknins.github.io/Opticmos/) ·
[Architecture](docs/ARCHITECTURE.md) ·
[Report a problem](https://github.com/Ronvaknins/Opticmos/issues)

![Opticmos with six channels, two of them recording](docs/screenshot.png)

> **Version 0.1, early development.** The engine, the stream inputs and the
> encoders and containers are covered by automated end-to-end tests (AMD encoding only
> runs where an AMD GPU is present). DeckLink capture is written against the official
> SDK and enumerates devices, but **has not yet been tested on a real card**. If you
> own one, please [report how it goes](https://github.com/Ronvaknins/Opticmos/issues).

## Install

1. Install the [Microsoft Visual C++ runtime (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe)
   if your PC doesn't have it yet.
2. Download `Opticmos-<version>-windows-x64.zip` from the
   [latest release](https://github.com/Ronvaknins/Opticmos/releases/latest) and unzip it.
3. Run `bin\Opticmos.exe`. The program is not code-signed, so Windows SmartScreen may
   ask you to confirm the first time.

You need 64-bit Windows 10 or 11. DeckLink cards also need
[Blackmagic Desktop Video](https://www.blackmagicdesign.com/support/family/capture-and-playback).

## Features

**Inputs**
- Blackmagic DeckLink (SDI/HDMI): automatic input-format detection, 8-bit or 10-bit
  (v210) capture, 2/8/16 channels of embedded audio, RP188/VITC timecode, signal-loss
  detection, devices tracked by persistent ID so channels survive slot changes.
- Network streams via FFmpeg: `srt://`, `rtsp://`, `rtmp://`, `udp://`/`rtp://`
  multicast, `http(s)://` (HLS) and files. D3D11VA hardware decoding, a no-data
  watchdog, automatic reconnection with back-off, and a playout buffer that turns
  bursty HLS/HTTP segment delivery into smooth real-time video.
- Built-in test signal: colour bars, 1 kHz tone at -18 dBFS, burnt-in timecode and a
  once-per-second flash/beep for checking A/V sync.

**Encoding** (per channel)
- GPU: H.264 / HEVC / AV1 on NVIDIA NVENC, Intel Quick Sync and AMD AMF — detected at
  startup, unavailable encoders are greyed out. HEVC/AV1 10-bit.
- CPU: Apple ProRes (Proxy → 4444 XQ), Avid DNxHR (LB → 444), Sony XDCAM HD422
  (50 Mb/s MPEG-2 4:2:2), x264, x265.
- Audio: PCM 16/24-bit or AAC, recorded as one multichannel track, stereo pairs or
  mono tracks (e.g. 8 mono tracks in MXF for broadcast).

**Containers**: QuickTime MOV, MXF OP1a, MP4, Matroska, MPEG-TS — only valid
codec/container combinations can be selected.

**Reliability**
- Capture threads never block: slow encoders or storage cause counted frame drops, not
  capture stalls; each channel is isolated from the others.
- Constant-frame-rate output with timestamp-based gap filling keeps audio and video in
  sync through signal drop-outs and network reconnects.
- Crash-safe fragmented MOV/MP4 (files stay playable after a power cut, and can be
  edited while growing); MXF/TS are robust by design.
- Free-space watchdog stops a recording cleanly before a disk fills up; new file when
  the input format changes; optional file segmentation.
- Keeps the PC awake while recording, MMCSS scheduling for capture threads,
  above-normal process priority, crash minidumps, daily log files, single-instance lock,
  atomic configuration saves.
- `--record` starts every channel automatically on launch (for unattended restarts).

## Building from source

Requirements: Windows 10/11 x64, Visual Studio 2022 with the *Desktop development
with C++* workload (includes CMake, Ninja and the Windows SDK), PowerShell. On
Windows 10, also [7-Zip](https://www.7-zip.org) to unpack the SDKs.

```powershell
# 1. Fetch the pinned SDKs into ./deps (FFmpeg 8.1.2 GPL shared build, Qt 6.11.3)
powershell -ExecutionPolicy Bypass -File scripts\bootstrap-deps.ps1

# 2. Configure, build and run the test suite
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Config release -Test
```

The application ends up in `build\windows\bin\Release\Opticmos.exe`, together with the
Qt and FFmpeg DLLs it needs. `build.ps1` enters the Visual Studio developer
environment on its own; from a *Developer PowerShell* you can also use the presets
directly (`cmake --preset windows`, `cmake --build --preset release`,
`ctest --preset release`).

The DeckLink SDK interface files are vendored in `third_party/decklink-sdk` — no
separate SDK download is needed to build. To *capture*, install
[Blackmagic Desktop Video](https://www.blackmagicdesign.com/support/family/capture-and-playback).

To make the same ZIP as the releases, run
`cpack --config build\windows\CPackConfig.cmake -C Release` after building.

CMake options: `OPTICMOS_WITH_DECKLINK` (ON), `OPTICMOS_BUILD_APP` (ON),
`OPTICMOS_BUILD_TESTS` (ON).

## Using it

Start `Opticmos.exe`, click **Add channel**, pick the input, the encoder, audio and
output settings, and press **REC** on the tile (or **Record all**).

```
Opticmos.exe [--config-dir <dir>] [--record]
  --config-dir  keep channels.json and logs in <dir> (portable setups)
  --record      start recording every channel as soon as its input is live
```

Configuration lives in `%LOCALAPPDATA%\Opticmos\Opticmos\channels.json`, logs and crash
dumps in `%LOCALAPPDATA%\Opticmos\Opticmos\logs` and `...\crashdumps`.

**Stream URL examples**

| Protocol | Example |
|---|---|
| SRT caller | `srt://192.168.1.20:9000?mode=caller&latency=200000` |
| SRT listener | `srt://:9000?mode=listener` |
| RTSP camera | `rtsp://user:pass@192.168.1.50:554/stream1` |
| RTMP pull | `rtmp://server/live/streamkey` |
| UDP multicast TS | `udp://@239.1.1.1:5000` |

### Command line recorder

`opticmos-cli` runs one channel headless — handy for servers, scripting and diagnosing
capture hardware:

```powershell
opticmos-cli devices        # DeckLink inputs + modes, usable GPU/CPU encoders
opticmos-cli analyze --url "http://server/live/index.m3u8"   # how smoothly an input delivers frames
opticmos-cli record --source decklink --device 0 --vcodec hevc_nvenc --bitrate 50 --container mov --out D:\Ingest
opticmos-cli record --url "srt://10.0.0.5:9000?mode=caller" --vcodec h264_nvenc --container mp4 --duration 3600
opticmos-cli record --interlaced --vcodec mpeg2video --container mxf --acodec pcm_s24le --audio-channels 8 --layout mono
```

## Project layout

```
src/core/            engine library (no Qt): sources, recorder, preview, channels
src/core/sources/    input implementations: DeckLink, FFmpeg streams, test pattern
src/app/             Qt 6 desktop application
src/cli/             opticmos-cli
tests/               unit tests + end-to-end recording tests (CTest)
third_party/         vendored DeckLink SDK interface definitions
licenses/            license texts shipped with the binaries
scripts/             dependency bootstrap and build scripts
docs/                architecture notes
```

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the threading and timing model,
and for how to add another capture-card SDK (AJA, Magewell, Deltacast, …).

## Roadmap

- Hardware validation of DeckLink capture (quad/8K cards, 4K, HDR), DeckLink
  input-connection selection (SDI/HDMI) and ancillary data (closed captions).
- More capture SDKs: AJA NTV2, Magewell, Deltacast, Bluefish444; NDI input.
- Zero-copy GPU pipeline: upload once, colour-convert and scale on the GPU
  (D3D11 compute / CUDA) and feed NVENC/QSV/AMF directly.
- Multiple outputs per channel (e.g. high-res + proxy), stream-copy recording for
  network inputs.
- Scheduled recordings, metadata entry, growing-file workflows for Premiere/Avid,
  remote control API.
- Linux build.

## Contributing

Bug reports, test results from capture hardware and pull requests are welcome. For a
recording problem, attach the log from `%LOCALAPPDATA%\Opticmos\Opticmos\logs` and check
it first for stream addresses you don't want to share. Contributions are accepted under
the project's license, GPL-3.0-or-later.

## License

Copyright (C) 2026 Ron Vaknin and the Opticmos contributors.

Opticmos is free software under the **GNU General Public License, version 3 or later**;
see [LICENSE](LICENSE). It uses FFmpeg (GPL build), Qt (LGPL) and the Blackmagic DeckLink
API; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for their licenses and source code.

Opticmos is an independent project. It is not affiliated with, sponsored by or endorsed by
NVIDIA, Blackmagic Design or any other company named here. Product names are
trademarks of their owners.
