# Third-party software

Opticmos is distributed under the GNU GPL v3 or later. It builds on the following
components, each under its own license.

## FFmpeg

Decoding, encoding, muxing and network protocols. Opticmos links to FFmpeg's shared
libraries (`avcodec`, `avformat`, `avutil`, `swscale`, `swresample`). The default build
uses the GPL "full_build-shared" binaries by Gyan Doshi (https://www.gyan.dev/ffmpeg/),
which include GPL components such as x264 and x265 — this is why Opticmos as a whole is
GPL. FFmpeg's own license and the source offer are in `deps/ffmpeg/LICENSE` and at
https://ffmpeg.org/legal.html.

## Qt

The desktop UI uses Qt 6 (Widgets, OpenGL, SVG) under the GNU LGPL v3, dynamically
linked. See https://www.qt.io/licensing/open-source-lgpl-obligations.

## Blackmagic DeckLink SDK

`third_party/decklink-sdk/win` contains the DeckLink API interface definitions (IDL)
from the Blackmagic DeckLink SDK 12.0. They are distributed under the permissive
license reproduced at the top of each file. The DeckLink runtime itself is part of the
Blackmagic Desktop Video driver, which users install separately; Opticmos loads it at
runtime through COM and does not redistribute it.

Note: FFmpeg's own build system classifies its DeckLink support as "nonfree" (not
combinable with GPL builds of FFmpeg). Opticmos uses the DeckLink API directly, not
through FFmpeg, the same way other GPL projects such as OBS Studio do; builds that want
to avoid the question entirely can configure with `-DOPTICMOS_WITH_DECKLINK=OFF`.
