# Third-party software

Opticmos is distributed under the GNU GPL v3 or later. It builds on the following
components, each under its own license.

## FFmpeg

Decoding, encoding, muxing and network protocols. Opticmos links to FFmpeg's shared
libraries (`avcodec`, `avformat`, `avutil`, `swscale`, `swresample`), unmodified.

- **Build:** FFmpeg 8.1.2 "full_build-shared" by Gyan Doshi, https://www.gyan.dev/ffmpeg/
- **License:** GNU GPL v3, because it includes GPL components such as x264 and x265.
  This is why Opticmos as a whole is GPL.
- **Source code:** https://github.com/FFmpeg/FFmpeg/commit/38b88335f9
  (also https://ffmpeg.org/releases/ffmpeg-8.1.2.tar.xz)

Release packages contain the license (`licenses/FFmpeg-LICENSE.txt`) and the build
information (`licenses/FFmpeg-BUILD-INFO.txt`), which lists the build configuration and
the libraries compiled in.

## Qt

The desktop UI uses Qt 6.11.3 (Core, Gui, Widgets, OpenGL, OpenGLWidgets, Svg, Network),
unmodified and dynamically linked, so you can replace the DLLs with your own build.

- **License:** GNU LGPL v3 (`licenses/Qt-LGPL-3.0.txt`), which supplements the GPL v3
  in `LICENSE`. Qt is copyright The Qt Company Ltd. and other contributors.
- **Source code:** https://download.qt.io/official_releases/qt/6.11/6.11.3/submodules/
  (`qtbase` and `qtsvg`)
- The third-party code inside Qt and its licenses are listed in the `licenses/qt*.spdx`
  files of a release package.

## Microsoft Visual C++ runtime

Not included. Opticmos needs it as a system library, and users install it from Microsoft:
https://aka.ms/vs/17/release/vc_redist.x64.exe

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
