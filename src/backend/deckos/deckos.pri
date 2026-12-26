# DeckOS services
QT *= network
include($$PWD/../../../thirdparty/rcheevos/rcheevos.pri)
include($$PWD/../../../thirdparty/miniz/miniz.pri)
include($$PWD/../../../thirdparty/lzma/lzma.pri)

HEADERS += \
    $$PWD/Archive.h \
    $$PWD/Catalog.h \
    $$PWD/DeckosApi.h \
    $$PWD/DeviceDownloads.h \
    $$PWD/Feeds.h \
    $$PWD/GameFiles.h \
    $$PWD/GameOverrides.h \
    $$PWD/Goldberg.h \
    $$PWD/ImageCache.h \
    $$PWD/InGame.h \
    $$PWD/LibraryStats.h \
    $$PWD/MediaLibrary.h \
    $$PWD/Permissions.h \
    $$PWD/RaMatcher.h \
    $$PWD/RomLibrary.h \
    $$PWD/Storage.h \
    $$PWD/StorageUsage.h \
    $$PWD/Recomps.h \
    $$PWD/KeyPacer.h \
    $$PWD/Community.h \
    $$PWD/Scraper.h \
    $$PWD/Trophies.h \
    $$PWD/ClusterTunePresets.h \
    $$PWD/Underclock.h \
    $$PWD/UnderclockCore.h \
    $$PWD/Updates.h \
    $$PWD/UserCollections.h \
    $$PWD/Web.h \

SOURCES += \
    $$PWD/Archive.cpp \
    $$PWD/Catalog.cpp \
    $$PWD/DeckosApi.cpp \
    $$PWD/DeviceDownloads.cpp \
    $$PWD/Feeds.cpp \
    $$PWD/GameFiles.cpp \
    $$PWD/GameOverrides.cpp \
    $$PWD/Goldberg.cpp \
    $$PWD/ImageCache.cpp \
    $$PWD/InGame.cpp \
    $$PWD/LibraryStats.cpp \
    $$PWD/MediaLibrary.cpp \
    $$PWD/Permissions.cpp \
    $$PWD/RaMatcher.cpp \
    $$PWD/RomLibrary.cpp \
    $$PWD/Storage.cpp \
    $$PWD/StorageUsage.cpp \
    $$PWD/Recomps.cpp \
    $$PWD/KeyPacer.cpp \
    $$PWD/Community.cpp \
    $$PWD/Scraper.cpp \
    $$PWD/Trophies.cpp \
    $$PWD/Underclock.cpp \
    $$PWD/UnderclockCore.cpp \
    $$PWD/Updates.cpp \
    $$PWD/UserCollections.cpp \
    $$PWD/Web.cpp \

