# DeckLink SDK interface definitions

Windows IDL files from the **Blackmagic DeckLink SDK 12.0**, compiled with MIDL at
build time (`cmake/DeckLinkSDK.cmake`).

- Source: OBS Studio repository, `plugins/decklink/win/decklink-sdk`, commit
  `79dd0214a86e714285ed13d65a29a4fc7e9bb8c1` ("decklink: Update SDK to 12.0").
- License: the Blackmagic Design license at the top of each file (permissive; allows
  redistribution and derivative works).

The DeckLink runtime is installed by Blackmagic Desktop Video; drivers from 12.0 on
implement these interfaces (verified to enumerate with Desktop Video 14.2.1).

To update: replace these files with the `Win/include` folder of a newer SDK from
https://www.blackmagicdesign.com/developer/products/capture-and-playback, check the
interfaces used in `src/core/sources/DeckLink*.cpp` (e.g. SDK 14.3 moved frame buffer
access to `IDeckLinkVideoBuffer`), and record the new version here.
