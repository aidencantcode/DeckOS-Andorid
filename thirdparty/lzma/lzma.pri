# LZMA SDK 26.06, the 7z decoder (unpacking the GoldBerg fork's .7z) - see README.md in this folder.
# Compiled straight into the backend library.

DEFINES *= Z7_PPMD_SUPPORT

SOURCES += \
    $$PWD/7zAlloc.c $$PWD/7zArcIn.c $$PWD/7zBuf.c $$PWD/7zBuf2.c $$PWD/7zCrc.c $$PWD/7zCrcOpt.c \
    $$PWD/7zDec.c $$PWD/7zStream.c $$PWD/Bcj2.c $$PWD/Bra.c $$PWD/Bra86.c $$PWD/BraIA64.c \
    $$PWD/CpuArch.c $$PWD/Delta.c $$PWD/Lzma2Dec.c $$PWD/LzmaDec.c $$PWD/Ppmd7.c $$PWD/Ppmd7Dec.c
