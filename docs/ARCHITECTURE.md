# Opticmos architecture

This note explains how media moves through Opticmos, which thread does what, and
the rules that keep recordings intact when something goes wrong. Read it before
changing the engine or adding a capture SDK.

## Layers

```
 src/app  (Qt 6 Widgets)          src/cli (opticmos-cli)         tests
      \                                 |                         /
       +--------------------------- src/core ---------------------+
       |  Engine ─ owns ─> Channel ─ owns ─> Source      (one per input)
       |                         ├──────> PreviewGenerator
       |                         └──────> Recorder       (one per recording)
       |  FormatCatalog, Config, Log, Platform, FileNaming
       +-----------------------------------------------------------+
                    FFmpeg (libav*)            DeckLink COM API
```

`src/core` has no Qt dependency. Configuration is plain structs (`Config.h`); the
desktop app serializes them to JSON (`ConfigStore`). The UI never receives callbacks
from engine threads: it *polls* channels (`status()`, `preview()`,
`takePeakLevels()`) from Qt timers, so a busy UI cannot back-pressure capture.

## Data flow and threads

```
 capture thread            Channel (fan-out, non-blocking)
 (DeckLink driver /  ──>   ├─> PreviewGenerator: replace "latest frame" slot
  stream reader /          │     └─ preview thread: downscale to ≤640 px YUV 4:2:0
  test generator)          │           (UI uploads 3 textures; shader does YUV→RGB)
                           ├─> audio peak meters (atomics)
                           └─> Recorder::pushVideo / pushAudio  (tryPush, never waits)
                                 │ bounded input queue (≈2 s or 768 MB of raw video)
                                 ▼
                           encode thread: CFR timeline, pixel-format conversion,
                           video + audio encoding, audio track splitting
                                 │ write queue (≤256 MB of packets; blocks the encoder)
                                 ▼
                           write thread: interleave + mux + disk I/O, finalize files
```

| Thread | Priority | May block on |
|---|---|---|
| Capture (per source) | MMCSS "Capture" | nothing (only short mutexes) |
| Preview (per channel) | below normal | nothing |
| Encode (per recording) | above normal | encoder, write-queue back-pressure |
| Write (per recording) | above normal | disk / network share |
| Housekeeping (engine) | normal | free-space queries |

If storage stalls, the write queue fills and slows the encoder; the input queue then
absorbs the stall, and only when that is full are frames dropped (and counted). The
capture thread is never delayed, so one slow channel or disk cannot affect another
channel.

## Timing model

Every frame carries a timestamp in microseconds on the source's clock (DeckLink
hardware stream time, stream PTS mapped to a continuous timeline, generator clock).

The recorder writes **constant-frame-rate** files. Each video frame is assigned a slot
`round((pts - t0) * fps)` relative to the first frame of the file:

- a slot in the future ⇒ the gap is filled by repeating the previous frame (up to
  10 s; longer gaps jump the timeline) — counted as *repeated*;
- a slot already used ⇒ the frame is late and skipped — counted as *skipped*.

Audio is converted to 32-bit planar 48 kHz and placed by timestamp too: drift of more
than 100 ms is corrected by inserting silence or dropping overlapping samples. Audio
before the first video frame is trimmed, so every file starts A/V-aligned.

`StreamSource` keeps one continuous timeline across reconnects: the first packet of a
new session continues from the last output timestamp plus the wall-clock time spent
reconnecting. A network outage therefore appears in the recording as a frozen frame of
the right length, and audio stays in sync afterwards.

`StreamSource` runs two threads per session: a network thread that reads packets into
a read-ahead buffer (up to 64 MB), and a decode thread. HLS/DASH, HTTP and file inputs
deliver far faster than real time — an HLS client receives each segment in one burst —
so for them the decode thread releases every video frame at its presentation time
(audio follows, interleaved). Without this, a 2 s segment arrives as 50 frames at once:
the preview jumps and the recorder's input queue overflows. If the buffer runs dry the
playout clock re-anchors instead of bursting; for live inputs it plays 1% faster when
the buffer grows well beyond its initial level (sender clock faster than ours).
Real-time protocols (SRT, RTSP, RTMP, UDP) are passed through for the lowest latency.
`opticmos-cli analyze` reports arrival-interval statistics and upstream timestamp gaps
for any input.

## File safety

- MOV/MP4 are written fragmented (`empty_moov` + 1 s fragments) by default: after a
  crash or power loss everything up to the last second is playable, and NLEs can open
  the file while it grows. MXF and MPEG-TS are naturally robust.
- A change of input resolution, frame rate or scan closes the current file and starts a
  new one; so does the optional segment duration.
- Output names never overwrite: `_2`, `_3`, … are appended when needed.
- The engine stops a recording (cleanly finalizing its file) when free space on its
  drive drops below 1 GB, and warns below 20 GB. Recording does not start below 2 GB.
- `channels.json` is written atomically (`QSaveFile`).

## GPU usage

- Encoding: NVENC / Quick Sync / AMF through FFmpeg. Availability is probed once at
  startup by opening each encoder; the UI only offers encoders that work.
- Decoding of network streams: D3D11VA (vendor independent), with software fallback
  per stream (e.g. for 4:2:2 profiles the GPU cannot decode).
- Preview: each tile uploads three small 8-bit planes and a fragment shader performs
  BT.709/BT.601 YUV→RGB; scaling to the tile size happens on the GPU.
- Pixel-format conversion for the encoder is currently swscale on the CPU (interlaced
  4:2:2→4:2:0 is converted per field). Moving this onto the GPU (D3D11 compute feeding
  the encoders' D3D11 input) is the main performance item on the roadmap.

## Adding a capture SDK

Implement `opticmos::Source` (`src/core/sources/Source.h`):

```cpp
class MySource final : public Source {
public:
    bool start(SourceSink* sink) override;  // return quickly; capture on SDK/own threads
    void stop() override;                   // must wait for in-flight callbacks
    std::string description() const override;
};
```

From the capture callback, build a `VideoFrame` (an `AVFrame` with a pixel format
FFmpeg understands — copy into a `PictureBufferPool` buffer rather than holding the
SDK's buffer — plus `VideoFormat`, timestamp in µs, optional timecode and the
`noSignal` flag) and call `sink->onVideoFrame()`; likewise `AudioFrame` /
`onAudioFrame()`. Report `Running`, `NoSignal`, `Reconnecting` or `Error` via
`onSourceState()`. Never block in the callback.

Then add a `SourceType`, its fields in `SourceConfig`, a case in
`SourceFactory.cpp`, JSON keys in `src/app/ConfigStore.cpp` and a page in
`ChannelDialog`. Keep the SDK optional behind a CMake option, like
`OPTICMOS_WITH_DECKLINK`.

## Adding an encoder or container

Encoders and containers are data in `FormatCatalog.cpp`: add an entry with its FFmpeg
encoder name, profiles/presets and pixel format rule, and list its codec ID in the
containers that can hold it. Encoder-specific options belong in
`Recorder::openVideoEncoder`. Add a line to `tests/CMakeLists.txt` so the combination is
recorded and verified end to end.
