# LZMA SDK - 7z decoder (DeckOS)

The C 7z decoder from Igor Pavlov's LZMA SDK, as published in the 7-Zip repository
`https://github.com/ip7z/7zip`, tag `26.06`, folder `C/` - only the files the SDK's own `7zdec`
example builds from (`C/Util/7z/makefile.gcc`), minus its `main()` and file helpers.

DeckOS uses it to unpack the Windows build of the GoldBerg Steam emulator fork (gbe_fork), which is
published as `.7z` only (`src/backend/deckos/Archive.cpp`).

License: **public domain** (every file says "Igor Pavlov : Public domain"). Unmodified.

Built with `Z7_PPMD_SUPPORT` (PPMd-compressed 7z archives), as `7zdec` is.
