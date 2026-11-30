# LZMA SDK 26.06, the 7z decoder (unpacking the GoldBerg fork's .7z) - see README.md in this folder.

add_library(lzma STATIC
    7zAlloc.c 7zArcIn.c 7zBuf.c 7zBuf2.c 7zCrc.c 7zCrcOpt.c 7zDec.c 7zStream.c
    Bcj2.c Bra.c Bra86.c BraIA64.c CpuArch.c Delta.c Lzma2Dec.c LzmaDec.c Ppmd7.c Ppmd7Dec.c)
# `#include "lzma/7z.h"`, as with qmake
target_include_directories(lzma PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_definitions(lzma PRIVATE Z7_PPMD_SUPPORT)
set_target_properties(lzma PROPERTIES POSITION_INDEPENDENT_CODE ON)
