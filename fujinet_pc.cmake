# FujiNet-PC

#cmake_minimum_required(VERSION 3.7.2...3.22)
cmake_minimum_required(VERSION 3.4...3.22)
project(fujinet-pc)

# C++ standard
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)
add_compile_options(-Werror)


if(FUJINET_TARGET STREQUAL "ATARI")
    # fujinet.build_platform
    set(FUJINET_BUILD_PLATFORM BUILD_ATARI)
    # fujinet.build_board (used by build_webui.py)
    set(FUJINET_BUILD_BOARD fujinet-pc-atari)
    # fujinet.build_bus
    set(FUJINET_BUILD_BUS SIO)
elseif(FUJINET_TARGET STREQUAL "APPLE")
    # fujinet.build_platform
    set(FUJINET_BUILD_PLATFORM BUILD_APPLE)
    # fujinet.build_board (used by build_webui.py)
    set(FUJINET_BUILD_BOARD fujinet-pc-apple)
    # fujinet.build_bus
    set(FUJINET_BUILD_BUS IWM)
elseif(FUJINET_TARGET STREQUAL "COCO")
    # fujinet.build_platform
    set(FUJINET_BUILD_PLATFORM BUILD_COCO)
    # fujinet.build_board (used by build_webui.py)
    set(FUJINET_BUILD_BOARD fujinet-pc-coco)
    # fujinet.build_bus
    set(FUJINET_BUILD_BUS DRIVEWIRE)
elseif(FUJINET_TARGET STREQUAL "RS232")
    # fujinet.build_platform
    set(FUJINET_BUILD_PLATFORM BUILD_RS232)
    # fujinet.build_board (used by build_webui.py)
    set(FUJINET_BUILD_BOARD fujinet-pc-rs232)
    # fujinet.build_bus
    set(FUJINET_BUILD_BUS RS232)
elseif(FUJINET_TARGET STREQUAL "LYNX")
    # fujinet.build_platform
    set(FUJINET_BUILD_PLATFORM BUILD_LYNX)
    # fujinet.build_board (used by build_webui.py)
    set(FUJINET_BUILD_BOARD fujinet-lynx-devkitc)
    # fujinet.build_bus
    set(FUJINET_BUILD_BUS LYNX)
elseif(FUJINET_TARGET STREQUAL "ADAM")
    # fujinet.build_platform
    set(FUJINET_BUILD_PLATFORM BUILD_ADAM)
    # fujinet.build_board (used by build_webui.py)
    set(FUJINET_BUILD_BOARD fujinet-pc-adam)
    # fujinet.build_bus
    set(FUJINET_BUILD_BUS ADAMNET)
elseif(FUJINET_TARGET STREQUAL "IEC")
    # fujinet.build_platform
    set(FUJINET_BUILD_PLATFORM BUILD_IEC)
    # fujinet.build_board (used by build_webui.py)
    set(FUJINET_BUILD_BOARD fujinet-pc-iec)
    # fujinet.build_bus
    set(FUJINET_BUILD_BUS IEC)
else()
    message(FATAL_ERROR "Invalid target: '${FUJINET_TARGET}'. Please choose from 'RS232', 'ATARI', 'APPLE', 'COCO', 'LYNX', 'ADAM', or 'IEC'.")
endif()

if(FUJINET_TARGET STREQUAL "APPLE")
    ######################## SLIP PROTOCOL PROCESSING
    set(SLIP_PROTOCOL "NET" CACHE STRING "Select the protocol type (NET or COM)")

    set_property(CACHE SLIP_PROTOCOL PROPERTY STRINGS "NET" "COM")

    if(NOT SLIP_PROTOCOL STREQUAL "NET" AND NOT SLIP_PROTOCOL STREQUAL "COM")
      message(FATAL_ERROR "Invalid value for SLIP_PROTOCOL: ${SLIP_PROTOCOL}. Please choose either NET or COM.")
    endif()

    # convert to values for C++ code to use as macros
    if(SLIP_PROTOCOL STREQUAL "NET")
        add_compile_definitions(SLIP_PROTOCOL_NET=1)
    elseif(SLIP_PROTOCOL STREQUAL "COM")
        add_compile_definitions(SLIP_PROTOCOL_COM=1)
        set(USE_LIBSERIAL TRUE)
    endif()

    message(STATUS "SLIP_PROTOCOL is ${SLIP_PROTOCOL}")
    ################################################
endif()

find_package(PkgConfig)


# # Determine MSYS environment
# # Check if MSYSTEM is defined and set variables accordingly
# if(DEFINED ENV{MSYSTEM})
#     if($ENV{MSYSTEM} STREQUAL "CLANG64")
#         set(MSYS_LIBRARY_PATH /clang64/lib)
#         set(MSYS_INCLUDE_PATH /clang64/include)
#     elseif($ENV{MSYSTEM} STREQUAL "MINGW64")
#         set(MSYS_LIBRARY_PATH /mingw64/lib)
#         set(MSYS_INCLUDE_PATH /mingw64/include)
#     elseif($ENV{MSYSTEM} STREQUAL "UCRT64")
#         set(MSYS_LIBRARY_PATH /ucrt64/lib)
#         set(MSYS_INCLUDE_PATH /ucrt64/include)
#     elseif($ENV{MSYSTEM} STREQUAL "CLANG32")
#         set(MSYS_LIBRARY_PATH /clang32/lib)
#         set(MSYS_INCLUDE_PATH /clang32/include)
#     endif()
# else()
#     # Handle the case where MSYSTEM is not defined (e.g., Linux or other environments)
#     set(MSYS_LIBRARY_PATH "")
#     set(MSYS_INCLUDE_PATH "")
# endif()

# platformio.data_dir (not used by FujiNet-PC)
#set(PLATFORM_DATA_DIR ${CMAKE_SOURCE_DIR}/data/${FUJINET_BUILD_PLATFORM})
# build output data directory (used by build_webui.py)
set(BUILD_DATA_DIR ${CMAKE_CURRENT_BINARY_DIR}/data)
# # ESP32 PIN map (not used by FujiNet-PC)
# set(FUJINET_PIN_MAP PINMAP_NONE)

# -DDBUG2 to enable monitor messages for a release build
# -DSKIP_SERVER_CERT_VERIFY does not work with MbedTLS
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -D${FUJINET_BUILD_PLATFORM} -DDEV_RELAY_SLIP -DFLASH_SPIFFS -DDBUG2 -DDEBUG_NETSTREAM")
set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -DVERBOSE_HTTP -D__PC_BUILD_DEBUG__")

# mongoose.c some compile options: -DMG_ENABLE_LINES=1 -DMG_ENABLE_DIRECTORY_LISTING=1 -DMG_ENABLE_SSI=1
# # use OpenSSL (MG_TLS=2)
# set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -D${FUJINET_BUILD_PLATFORM} -DMG_TLS=2 -DMG_ENABLE_LOG=0")

# use MbedTLS (MG_TLS=1)
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -D${FUJINET_BUILD_PLATFORM} -DMG_TLS=1 -DMG_ENABLE_LOG=0 -DDEV_RELAY_SLIP")
# MG_TLS needed by mgHttpClient
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DMG_TLS=1")
# additional debug when investigating TLS issue
# set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -DMG_ENABLE_LOG=1 -DMBEDTLS_X509_CRT_PARSE_C=1 -DMBEDTLS_DEBUG_C=1")
# set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -DMG_ENABLE_LOG=1 -DMBEDTLS_X509_CRT_PARSE_C=1 -DMBEDTLS_DEBUG_C=1")

# alternatively, to use mongoose build-in TLS (MG_TLS=0)
# set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -D${FUJINET_BUILD_PLATFORM} -DMG_TLS=3 -DMG_ENABLE_LOG=0 -DDEV_RELAY_SLIP")

# INCLUDE (CheckIncludeFiles)
# CHECK_INCLUDE_FILES (bsd/string.h HAVE_BSD_STRING_H)
# CONFIGURE_FILE(${CMAKE_CURRENT_SOURCE_DIR}/config.h.in ${CMAKE_CURRENT_BINARY_DIR}/include/config.h)
# set(INCLUDE_DIRS include ${CMAKE_CURRENT_BINARY_DIR}/include

# Add additional debug if set
if(DEFINED DEBUG_NO_REBOOT)
    set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -DDEBUG_NO_REBOOT=1")
endif()

set(INCLUDE_DIRS include
    lib/compat lib/config lib/utils lib/hardware lib/clipboard
    lib/FileSystem
    lib/tcpip lib/ftp lib/TNFSlib lib/telnet lib/display lib/fnjson lib/fnhtml lib/fntext lib/fnxml lib/charset
    lib/tinyxml2
    lib/image lib/image/atari lib/image/apple lib/image/coco lib/image/msdos lib/image/tms9918
    lib/image/v9938 lib/image/zxspectrum lib/image/c64
    lib/webdav lib/http lib/sam lib/task
    lib/modem-sniffer lib/printer-emulator
    lib/network-protocol
    lib/fuji lib/bus lib/device lib/media
    lib/device/fujiDevice lib/device/fujiClock lib/device/NDevice lib/device/FujiDiskDrive lib/device/Cartridge
    lib/encrypt
    lib/devrelay/commands lib/devrelay/service lib/devrelay/slip lib/devrelay/types
    lib/encoding
    components_pc/mongoose
    components_pc/miniaudio
    components_pc/cJSON
    components_pc/tjpgd
    components_pc/miniz
    components_pc/libsmb2/include
    components_pc/libssh/include
    components_pc/libnfs/include
    components/gumbo
    components/gumbo-query
)

set(SOURCES src/main.cpp
    lib/config/fnConfig.h lib/config/fnConfig.cpp
    lib/config/fnPassword.h lib/config/fnPassword.cpp
    lib/config/fnc_bt.cpp
    lib/config/fnc_cassette.cpp
    lib/config/fnc_cpm.cpp
    lib/config/fnc_enable.cpp
    lib/config/fnc_gdrive.cpp
    lib/config/fnc_s3.cpp
    lib/config/fnc_onedrive.cpp
    lib/config/fnc_general.cpp
    lib/config/fnc_hosts.cpp
    lib/config/fnc_load.cpp
    lib/config/fnc_modem.cpp
    lib/config/fnc_mounts.cpp
    lib/config/fnc_network.cpp
    lib/config/fnc_phonebook.cpp
    lib/config/fnc_printer.cpp
    lib/config/fnc_save.cpp
    lib/config/fnc_serial.cpp
    lib/config/fnc_util.cpp
    lib/config/fnc_wifi.cpp
    include/debug.h
    lib/device/fujiClock/fujiClock.h lib/device/fujiClock/fujiClock.cpp
    lib/device/FujiDiskDrive/FujiDiskDrive.h
    lib/device/FujiDiskDrive/PercomBlock.h lib/device/FujiDiskDrive/PercomBlock.cpp
    lib/clipboard/clipboardManager.h lib/clipboard/clipboardManager.cpp
    lib/clipboard/clipboardSnippet.h
    lib/clipboard/clipboardStore.h lib/clipboard/clipboardStore.cpp
    lib/utils/utils.h lib/utils/utils.cpp
    lib/utils/util_uuid.h lib/utils/util_uuid.cpp
    lib/utils/cbuf.h lib/utils/cbuf.cpp
    lib/utils/fn_time.h lib/utils/fn_time.cpp
    lib/utils/string_utils.h lib/utils/string_utils.cpp
    lib/utils/string_view_utils.h lib/utils/string_view_utils.cpp
    lib/utils/peoples_url_parser.h lib/utils/peoples_url_parser.cpp
    lib/utils/punycode.h lib/utils/punycode.cpp
    lib/utils/U8Char.h lib/utils/U8Char.cpp
    lib/hardware/fnWiFi.h lib/hardware/fnDummyWiFi.h lib/hardware/fnDummyWiFi.cpp
    lib/hardware/led.h lib/hardware/led.cpp
    lib/hardware/COMChannel.h lib/hardware/COMChannel.cpp
    lib/hardware/IOChannel.h lib/hardware/IOChannel.cpp
    lib/hardware/TTYChannel.h lib/hardware/TTYChannel.cpp
    lib/hardware/fnSystem.h lib/hardware/fnSystem.cpp lib/hardware/fnSystemNet.cpp
    lib/FileSystem/fnDirCache.h lib/FileSystem/fnDirCache.cpp
    lib/FileSystem/fnFSDirEntry.h
    lib/FileSystem/fnFileCache.h lib/FileSystem/fnFileCache.cpp
    lib/FileSystem/fnFS.h lib/FileSystem/fnFS.cpp
    lib/FileSystem/fnFsSPIFFS.h lib/FileSystem/fnFsSPIFFS.cpp
    lib/FileSystem/fnFsSD.h lib/FileSystem/fnFsSD.cpp
    lib/FileSystem/fnFsTNFS.h lib/FileSystem/fnFsTNFS.cpp
    lib/FileSystem/fnFsSMB.h lib/FileSystem/fnFsSMB.cpp
    lib/FileSystem/fnFsNFS.h lib/FileSystem/fnFsNFS.cpp
    lib/FileSystem/fnFsFTP.h lib/FileSystem/fnFsFTP.cpp
    lib/FileSystem/fnFsHTTP.h lib/FileSystem/fnFsHTTP.cpp
    lib/FileSystem/fnFsAFP.h lib/FileSystem/fnFsAFP.cpp
    lib/FileSystem/fnFile.h lib/FileSystem/fnFile.cpp
    lib/FileSystem/fnFileLocal.h lib/FileSystem/fnFileLocal.cpp
    lib/FileSystem/fnFileTNFS.h lib/FileSystem/fnFileTNFS.cpp
    lib/FileSystem/fnFileSMB.h lib/FileSystem/fnFileSMB.cpp
    lib/FileSystem/fnFileNFS.h lib/FileSystem/fnFileNFS.cpp
    lib/FileSystem/fnFileMem.h lib/FileSystem/fnFileMem.cpp
    lib/FileSystem/fnFileHTTP.h lib/FileSystem/fnFileHTTP.cpp
    lib/FileSystem/fnFileFTP.h lib/FileSystem/fnFileFTP.cpp
    lib/FileSystem/fnFileAFP.h lib/FileSystem/fnFileAFP.cpp
    lib/FileSystem/fnio.h lib/FileSystem/fnio.cpp
    lib/tcpip/fnDNS.h lib/tcpip/fnDNS.cpp
    lib/tcpip/fnUDP.h lib/tcpip/fnUDP.cpp
    lib/tcpip/fnTcpClient.h lib/tcpip/fnTcpClient.cpp
    lib/tcpip/fnTcpClientSecure.h lib/tcpip/fnTcpClientSecure.cpp
    lib/tcpip/fnTcpServer.h lib/tcpip/fnTcpServer.cpp
    lib/ftp/fnFTP.h lib/ftp/fnFTP.cpp
    lib/ftp/FtpConnection.h lib/ftp/FtpConnection.cpp
    lib/TNFSlib/tnfslibMountInfo.h lib/TNFSlib/tnfslibMountInfo.cpp
    lib/TNFSlib/tnfslib.h lib/TNFSlib/tnfslib.cpp
    lib/TNFSlib/tnfslib_udp.h lib/TNFSlib/tnfslib_udp_testing.cpp
    lib/telnet/libtelnet.h lib/telnet/libtelnet.c
    lib/fnjson/fnjson.h lib/fnjson/fnjson.cpp
    lib/fnhtml/fnhtml.h lib/fnhtml/fnhtml.cpp
    lib/fntext/fn_query_flags.h
    lib/fntext/fn_sanitize.h lib/fntext/fn_sanitize.cpp
    lib/charset/charset.h lib/charset/charset.cpp
    lib/charset/transcoder.h lib/charset/transcoder.cpp
    lib/charset/charset_tables.h lib/charset/charset_tables.cpp
    lib/fnxml/fnxml.h lib/fnxml/fnxml.cpp
    lib/fnxml/fnxml_query.h lib/fnxml/fnxml_query.cpp
    lib/tinyxml2/tinyxml2.h lib/tinyxml2/tinyxml2.cpp
    lib/image/ImageError.h lib/image/ImageError.cpp
    lib/image/ImageLimits.h
    lib/image/ImageSource.h
    lib/image/ImageMemory.h lib/image/ImageMemory.cpp
    lib/image/ImageReader.h lib/image/ImageReader.cpp
    lib/image/ImagePacket.h
    lib/image/RowSink.h
    lib/image/ImageDecoder.h lib/image/ImageDecoder.cpp
    lib/image/image_rom.h
    lib/image/JPEGHeader.h lib/image/JPEGHeader.cpp
    lib/image/JPEGMarker.h lib/image/JPEGMarker.cpp
    lib/image/EXIFOrientation.h lib/image/EXIFOrientation.cpp
    lib/image/Orientation.h lib/image/Orientation.cpp
    lib/image/JPEGDecoder.h lib/image/JPEGDecoder.cpp
    lib/image/JPEGReducedDecoder.h lib/image/JPEGReducedDecoder.cpp
    lib/image/PNGDecoder.h lib/image/PNGDecoder.cpp
    lib/image/GIFDecoder.h lib/image/GIFDecoder.cpp
    lib/image/Canvas.h lib/image/Canvas.cpp
    lib/image/Rect.h
    lib/image/PixelShape.h
    lib/image/SpecText.h lib/image/SpecText.cpp
    lib/image/PictureFit.h lib/image/PictureFit.cpp
    lib/image/Resampler.h lib/image/Resampler.cpp
    lib/image/YCC.h
    lib/image/GrayMap.h lib/image/GrayMap.cpp
    lib/image/LevelHistogram.h lib/image/LevelHistogram.cpp
    lib/image/PackedRows.h lib/image/PackedRows.cpp
    lib/image/ErrorDiffusion.h
    lib/image/Dither.h lib/image/Dither.cpp
    lib/image/PaletteQuantizer.h lib/image/PaletteQuantizer.cpp
    lib/image/MedianCut.h lib/image/MedianCut.cpp
    lib/image/InverseColorMatcher.h lib/image/InverseColorMatcher.cpp
    lib/image/ScreenFormat.h
    lib/image/HardwarePalette.h lib/image/HardwarePalette.cpp
    lib/image/IndexedSettings.h lib/image/IndexedSettings.cpp
    lib/image/IndexedFormat.h lib/image/IndexedFormat.cpp
    lib/image/AdaptivePaletteFormat.h lib/image/AdaptivePaletteFormat.cpp
    lib/image/CellScreen.h lib/image/CellFormat.h lib/image/CellFormat.cpp
    lib/image/image_formats.h lib/image/image_formats.cpp
    lib/image/SpecSettings.h lib/image/SpecSettings.cpp
    lib/image/ImageSpec.h lib/image/ImageSpec.cpp
    lib/image/atari/AtariPalette.h lib/image/atari/AtariPalette.cpp
    lib/image/atari/VBXEFormat.h lib/image/atari/VBXEFormat.cpp
    lib/image/coco/GIMEPalette.h
    lib/image/apple/AppleLoresPalette.h lib/image/apple/AppleLoresPalette.cpp
    lib/image/apple/AppleHiresSink.h lib/image/apple/AppleHiresSink.cpp
    lib/image/apple/AppleFormat.h lib/image/apple/AppleFormat.cpp
    lib/image/msdos/CGAPalette.h lib/image/msdos/CGAPalette.cpp
    lib/image/msdos/CGARows.h lib/image/msdos/CGARows.cpp
    lib/image/msdos/CGAFormat.h lib/image/msdos/CGAFormat.cpp
    lib/image/msdos/VGAFormat.h lib/image/msdos/VGAFormat.cpp
    lib/image/tms9918/TMS9918Palette.h lib/image/tms9918/TMS9918Palette.cpp
    lib/image/tms9918/TMS9918Screen.h lib/image/tms9918/TMS9918Screen.cpp
    lib/image/v9938/V9938Palette.h lib/image/v9938/V9938Palette.cpp
    lib/image/v9938/Screen5Format.h lib/image/v9938/Screen5Format.cpp
    lib/image/v9938/Screen8Format.h lib/image/v9938/Screen8Format.cpp
    lib/image/zxspectrum/ZXSpectrumPalette.h lib/image/zxspectrum/ZXSpectrumPalette.cpp
    lib/image/zxspectrum/ZXSpectrumScreen.h lib/image/zxspectrum/ZXSpectrumScreen.cpp
    lib/image/c64/C64Palette.h lib/image/c64/C64Palette.cpp
    lib/image/c64/C64Screen.h lib/image/c64/C64Screen.cpp
    lib/image/ImageConversion.h lib/image/ImageConversion.cpp
    components/gumbo-query/Document.cpp components/gumbo-query/Node.cpp components/gumbo-query/Object.cpp
    components/gumbo-query/Parser.cpp components/gumbo-query/QueryUtil.cpp components/gumbo-query/Selection.cpp
    components/gumbo-query/Selector.cpp
    components_pc/mongoose/mongoose.h components_pc/mongoose/mongoose.c
    lib/webdav/WebDAV.h lib/webdav/WebDAV.cpp
    lib/webdav/IndexParser.h lib/webdav/IndexParser.cpp
    lib/http/httpService.h lib/http/mgHttpService.cpp
    lib/http/google_scopes.h
    lib/http/httpServiceParser.h lib/http/httpServiceParser.cpp
    lib/http/httpServiceConfigurator.h lib/http/httpServiceConfigurator.cpp
    lib/http/appKeyManager.h lib/http/appKeyManager.cpp
    lib/http/fileManager.h lib/http/fileManager.cpp
    lib/http/fnSession.h lib/http/fnSession.cpp
    lib/http/httpServiceBrowse.h lib/http/httpServiceBrowse.cpp
    lib/http/httpServiceApi.h lib/http/httpServiceApi.cpp
    lib/http/mgHttpClient.h lib/http/mgHttpClient.cpp
    lib/task/BackgroundJob.h lib/task/BackgroundJob.cpp
    lib/task/fnTask.h lib/task/fnTask.cpp
    lib/task/fnTaskManager.h lib/task/fnTaskManager.cpp
    lib/printer-emulator/atari_1020.h lib/printer-emulator/atari_1020.cpp
    lib/printer-emulator/atari_1025.h lib/printer-emulator/atari_1025.cpp
    lib/printer-emulator/atari_1027.h lib/printer-emulator/atari_1027.cpp
    lib/printer-emulator/atari_1029.h lib/printer-emulator/atari_1029.cpp
    lib/printer-emulator/atari_820.h lib/printer-emulator/atari_820.cpp
    lib/printer-emulator/atari_822.h lib/printer-emulator/atari_822.cpp
    lib/printer-emulator/atari_825.h lib/printer-emulator/atari_825.cpp
    lib/printer-emulator/atari_xdm121.h lib/printer-emulator/atari_xdm121.cpp
    lib/printer-emulator/atari_xmm801.h lib/printer-emulator/atari_xmm801.cpp
    lib/printer-emulator/epson_80.h lib/printer-emulator/epson_80.cpp
    lib/printer-emulator/epson_tps.h
    lib/printer-emulator/file_printer.h lib/printer-emulator/file_printer.cpp
    lib/printer-emulator/html_printer.h lib/printer-emulator/html_printer.cpp
    lib/printer-emulator/okimate_10.h lib/printer-emulator/okimate_10.cpp
    lib/printer-emulator/pdf_printer.h lib/printer-emulator/pdf_printer.cpp
    lib/printer-emulator/png_printer.h lib/printer-emulator/png_printer.cpp
    lib/printer-emulator/printer_emulator.h lib/printer-emulator/printer_emulator.cpp
    lib/printer-emulator/svg_plotter.h lib/printer-emulator/svg_plotter.cpp
    lib/network-protocol/NetworkProtocolFactory.h lib/network-protocol/NetworkProtocolFactory.cpp
    lib/network-protocol/networkStatus.h lib/network-protocol/status_error_codes.h
    lib/network-protocol/Protocol.h lib/network-protocol/Protocol.cpp
    lib/network-protocol/CLIPBOARD.h lib/network-protocol/CLIPBOARD.cpp
    lib/network-protocol/CPM.h lib/network-protocol/CPM.cpp
    lib/network-protocol/GDRIVE.h lib/network-protocol/GDRIVE.cpp
    lib/network-protocol/ONEDRIVE.h lib/network-protocol/ONEDRIVE.cpp
    lib/network-protocol/text_format.h
    lib/network-protocol/Mailbox.h lib/network-protocol/Mailbox.cpp
    lib/network-protocol/mail_draft.h lib/network-protocol/mail_draft.cpp
    lib/network-protocol/GMAIL.h lib/network-protocol/GMAIL.cpp
    lib/network-protocol/Calendar.h lib/network-protocol/Calendar.cpp
    lib/network-protocol/calendar_draft.h lib/network-protocol/calendar_draft.cpp
    lib/network-protocol/GCAL.h lib/network-protocol/GCAL.cpp
    lib/network-protocol/ICAL.h lib/network-protocol/ICAL.cpp
    lib/network-protocol/IMAPS.h lib/network-protocol/IMAPS.cpp
    lib/network-protocol/Test.h lib/network-protocol/Test.cpp
    lib/network-protocol/TCP.h lib/network-protocol/TCP.cpp
    lib/network-protocol/TLS.h lib/network-protocol/TLS.cpp
    lib/network-protocol/UDP.h lib/network-protocol/UDP.cpp
    lib/network-protocol/Telnet.h lib/network-protocol/Telnet.cpp
    lib/network-protocol/FS.h lib/network-protocol/FS.cpp
    lib/network-protocol/FTP.h lib/network-protocol/FTP.cpp
    lib/network-protocol/TNFS.h lib/network-protocol/TNFS.cpp
    lib/network-protocol/HTTP.h lib/network-protocol/HTTP.cpp
    lib/network-protocol/WS.h lib/network-protocol/WS.cpp
    lib/network-protocol/WSS.h lib/network-protocol/WSS.cpp
    lib/network-protocol/mgWebSocketClient.h lib/network-protocol/mgWebSocketClient.cpp
    lib/network-protocol/SMB.h lib/network-protocol/SMB.cpp
    lib/network-protocol/NFS.h lib/network-protocol/NFS.cpp
    lib/afp/AFPClient.h lib/afp/AFPClient.cpp
    lib/afp/AFPSession.h lib/afp/AFPSession.cpp
    lib/afp/AFPFile.h lib/afp/AFPFile.cpp
    lib/afp/AFPPath.h lib/afp/AFPPath.cpp
    lib/network-protocol/AFP.h lib/network-protocol/AFP.cpp
    lib/network-protocol/S3.h lib/network-protocol/S3.cpp
    lib/network-protocol/SSH.h lib/network-protocol/SSH.cpp
    lib/network-protocol/SFTP.h lib/network-protocol/SFTP.cpp
    lib/network-protocol/SSHKeygen.h lib/network-protocol/SSHKeygen.cpp
    lib/network-protocol/SSHCopyId.h lib/network-protocol/SSHCopyId.cpp
    lib/network-protocol/SD.h lib/network-protocol/SD.cpp
    lib/fuji/fujiHost.h lib/fuji/fujiHost.cpp
    lib/fuji/FujiMediaConfig.h lib/fuji/FujiMediaConfig.cpp
    lib/fuji/diskAccess.h
    lib/bus/bus.h lib/bus/bus.cpp
    lib/bus/DaisyChain.h lib/bus/DaisyChain.cpp
    lib/bus/FujiBusPacket.h lib/bus/FujiBusPacket.cpp
    lib/device/device.h
    lib/device/disk.h
    lib/device/printer.h
    lib/device/modem.h
    lib/device/cassette.h
    lib/device/fujiDevice/fujiDevice.h lib/device/fujiDevice/fujiDevice.cpp
    lib/device/Cartridge/Cartridge.h lib/device/Cartridge/Cartridge.cpp
    lib/device/fujiDevice/FujiDeviceMixin.h
    lib/device/fujiDevice/Base64Mixin.h lib/device/fujiDevice/Base64Mixin.cpp
    lib/device/fujiDevice/HashMixin.h lib/device/fujiDevice/HashMixin.cpp
    lib/device/fujiDevice/QRMixin.h lib/device/fujiDevice/QRMixin.cpp
    lib/device/fujiDevice/AppKeyMixin.h lib/device/fujiDevice/AppKeyMixin.cpp
    lib/device/NDevice/NDevice.h lib/device/NDevice/NDevice.cpp
    lib/device/NDevice/NParser.h lib/device/NDevice/NParser.cpp
    lib/device/NDevice/JSONParser.h lib/device/NDevice/JSONParser.cpp
    lib/device/NDevice/ImageParser.h lib/device/NDevice/ImageParser.cpp
    lib/device/NDevice/HTMLParser.h lib/device/NDevice/HTMLParser.cpp
    lib/device/NDevice/XMLParser.h lib/device/NDevice/XMLParser.cpp
    lib/device/NDevice/NResponseBuffer.h lib/device/NDevice/NResponseBuffer.cpp
    lib/device/netstream.h
    lib/device/siocpm.h
    lib/modem-sniffer/modem-sniffer.h lib/modem-sniffer/modem-sniffer.cpp
    lib/media/media.h lib/media/media.cpp lib/media/MediaFormats.h
    lib/media/rom/ROMMedia.h lib/media/rom/ROMMedia.cpp
    lib/media/rom/LegacyROMMedia.h lib/media/rom/LegacyROMMedia.cpp
    lib/media/disk/DiskMedia.h lib/media/disk/DiskMedia.cpp
    lib/media/disk/BlockMedia.h lib/media/disk/BlockMedia.cpp
    lib/media/disk/RawDisk.h lib/media/disk/RawDisk.cpp
    lib/media/disk/MSXDiskImage.h lib/media/disk/MSXDiskImage.cpp
    lib/media/disk/IMDImage.h lib/media/disk/IMDImage.cpp
    lib/media/disk/IMDDisk.h lib/media/disk/IMDDisk.cpp
    lib/media/disk/AltairDSK.h lib/media/disk/AltairDSK.cpp
    lib/media/disk/JV1Disk.h lib/media/disk/JV1Disk.cpp
    lib/media/disk/CoCoDSK.h lib/media/disk/CoCoDSK.cpp
    lib/media/disk/CoCoDMK.h lib/media/disk/CoCoDMK.cpp
    lib/media/disk/DragonVDK.h lib/media/disk/DragonVDK.cpp

    lib/media/disk/CoCoCAS.h lib/media/disk/CoCoCAS.cpp
    lib/media/disk/AdamDDP.h lib/media/disk/AdamDDP.cpp
    lib/media/disk/AdamDSK.h lib/media/disk/AdamDSK.cpp
    lib/media/disk/LynxImage.h lib/media/disk/LynxImage.cpp
    lib/media/disk/Apple2MG.h lib/media/disk/Apple2MG.cpp
    lib/media/disk/ATRMedia.h lib/media/disk/ATRMedia.cpp
    lib/media/disk/XEXMedia.h lib/media/disk/XEXMedia.cpp
    lib/media/disk/ATXMedia.h lib/media/disk/ATXMedia.cpp
    lib/media/disk/TrackTranslator.h lib/media/disk/TrackTranslator.cpp
    lib/media/disk/HD20Media.h lib/media/disk/HD20Media.cpp
    lib/media/disk/DiskCopy42Media.h lib/media/disk/DiskCopy42Media.cpp
    lib/media/disk/MacDriveMedia.h lib/media/disk/MacDriveMedia.cpp
    lib/media/disk/AppleGCRCodec.h lib/media/disk/AppleGCRCodec.cpp
    lib/media/disk/casSource.h lib/media/disk/casSourceFile.h
    lib/media/disk/casReader.h lib/media/disk/casReader.cpp
    lib/media/disk/casIndex.h lib/media/disk/casIndex.cpp
    lib/media/disk/decbLayout.h lib/media/disk/decbLayout.cpp

    lib/media/rom/Atari2600ROM.h lib/media/rom/Atari2600ROM.cpp
    lib/media/rom/Atari2600Mapper.h lib/media/rom/Atari2600Mapper.cpp
    lib/media/rom/Atari5200ROM.h lib/media/rom/Atari5200ROM.cpp
    lib/media/rom/Atari7800ROM.h lib/media/rom/Atari7800ROM.cpp
    lib/media/rom/ChannelFROM.h lib/media/rom/ChannelFROM.cpp
    lib/media/rom/CoCoCartROM.h lib/media/rom/CoCoCartROM.cpp
    lib/media/rom/ColecoROM.h lib/media/rom/ColecoROM.cpp
    lib/media/rom/IntellicartROM.h lib/media/rom/IntellicartROM.cpp
    lib/media/rom/IntellivisionROM.h lib/media/rom/IntellivisionROM.cpp
    lib/media/rom/MSXROM.h lib/media/rom/MSXROM.cpp
    lib/media/rom/MSXROMDatabase.h lib/media/rom/MSXROMDatabase.cpp lib/media/rom/MSXROMDatabaseFile.cpp
    lib/media/rom/PMD85ROM.h lib/media/rom/PMD85ROM.cpp
    lib/media/rom/NESROM.h lib/media/rom/NESROM.cpp
    lib/media/rom/SegaMasterROM.h lib/media/rom/SegaMasterROM.cpp
    lib/media/rom/StudioIIROM.h lib/media/rom/StudioIIROM.cpp
    lib/media/rom/ZXSpectrumROM.h lib/media/rom/ZXSpectrumROM.cpp
    lib/encoding/base64.h lib/encoding/base64.cpp
    lib/encoding/hash.h lib/encoding/hash.cpp
    lib/qrcode/qrcode.h lib/qrcode/qrcode.c
    lib/qrcode/qrmanager.h lib/qrcode/qrmanager.cpp
    lib/encrypt/crypt.h lib/encrypt/crypt.cpp
    lib/compat/compat_inet.c
    lib/compat/compat_gettimeofday.h lib/compat/compat_gettimeofday.c
)

if(FUJINET_TARGET STREQUAL "ATARI")
    list(APPEND SOURCES

    lib/bus/sio/sio.h lib/bus/sio/sio.cpp
    lib/bus/sio/FujiSIOPacket.h lib/bus/sio/FujiSIOPacket.cpp
    lib/bus/sio/NetSIO.h lib/bus/sio/NetSIO.cpp
    lib/media/atari/casTape.h

    lib/device/sio/disk.h lib/device/sio/disk.cpp
    lib/device/sio/mediatype.h lib/device/sio/diskStatus.h
    lib/device/sio/printer.h lib/device/sio/printer.cpp
    lib/device/sio/cassetteRewindRequest.h
    lib/device/sio/cassetteTrail.h lib/device/sio/cassetteTrail.cpp
    lib/device/sio/printerlist.h lib/device/sio/printerlist.cpp
    lib/device/sio/cassette.h lib/device/sio/cassette.cpp
    lib/device/sio/sioFuji.h lib/device/sio/sioFuji.cpp
    lib/device/sio/sioNetwork.h lib/device/sio/sioNetwork.cpp
    lib/device/sio/netstream.h lib/device/sio/netstream.cpp
    lib/device/sio/voice.h lib/device/sio/voice.cpp
    lib/device/sio/sioClock.h lib/device/sio/sioClock.cpp
    lib/device/sio/siocpm.h lib/device/sio/siocpm.cpp
    lib/device/sio/pclink.h lib/device/sio/pclink.cpp
    lib/device/sio/modem.h lib/device/sio/modem.cpp

    )
endif()

# support for SAM audio playback
list(APPEND SOURCES
    lib/sam/ReciterTabs.h
    lib/sam/reciter.h lib/sam/reciter.c
    lib/sam/RenderTabs.h
    lib/sam/render.h lib/sam/render.c
    lib/sam/SamTabs.h
    lib/sam/sam.h lib/sam/sam.c
    lib/sam/samdebug.h lib/sam/samdebug.c
    lib/sam/samlib.h lib/sam/samlib.cpp
)

if(FUJINET_TARGET STREQUAL "APPLE")
    list(APPEND SOURCES

    lib/bus/iwm/iwm_slip.h lib/utils/std_extensions.hpp lib/bus/iwm/iwm_slip.cpp
    lib/bus/iwm/connector.h
    lib/bus/iwm/iwm.h lib/bus/iwm/iwm.cpp
    lib/bus/iwm/FujiIWMPacket.h lib/bus/iwm/FujiIWMPacket.cpp
    lib/bus/iwm/IWMBusIDMap.h lib/bus/iwm/IWMBusIDMap.cpp

    lib/devrelay/util.h lib/devrelay/util.cpp
    lib/devrelay/types/Request.h lib/devrelay/types/Request.cpp
    lib/devrelay/types/Response.h lib/devrelay/types/Response.cpp
    lib/devrelay/service/Listener.h lib/devrelay/service/Listener.cpp
    lib/devrelay/service/Connection.h lib/devrelay/service/Connection.cpp
    lib/devrelay/service/Requestor.h lib/devrelay/service/Requestor.cpp
    lib/devrelay/slip/SLIP.h lib/devrelay/slip/SLIP.cpp
    lib/devrelay/commands/Control.h lib/devrelay/commands/Control.cpp
    lib/devrelay/commands/WriteBlock.h lib/devrelay/commands/WriteBlock.cpp
    lib/devrelay/commands/Close.h lib/devrelay/commands/Close.cpp
    lib/devrelay/commands/ReadBlock.h lib/devrelay/commands/ReadBlock.cpp
    lib/devrelay/commands/Read.h lib/devrelay/commands/Read.cpp
    lib/devrelay/commands/Open.h lib/devrelay/commands/Open.cpp
    lib/devrelay/commands/Format.h lib/devrelay/commands/Format.cpp
    lib/devrelay/commands/Write.h lib/devrelay/commands/Write.cpp
    lib/devrelay/commands/Init.h lib/devrelay/commands/Init.cpp
    lib/devrelay/commands/Status.h lib/devrelay/commands/Status.cpp

    lib/device/iwm/disk.h lib/device/iwm/disk.cpp lib/device/iwm/mediatype.h
    lib/device/iwm/disk2.h lib/device/iwm/disk2.cpp
    lib/device/iwm/printer.h lib/device/iwm/printer.cpp
    lib/device/iwm/printerlist.h lib/device/iwm/printerlist.cpp
    lib/device/iwm/modem.h lib/device/iwm/modem.cpp
    lib/device/iwm/iwmFuji.h lib/device/iwm/iwmFuji.cpp
    lib/device/iwm/iwmNetwork.h lib/device/iwm/iwmNetwork.cpp
    lib/device/iwm/iwmClock.h lib/device/iwm/iwmClock.cpp
    lib/device/iwm/cpm.h lib/device/iwm/cpm.cpp

    )

    if(SLIP_PROTOCOL STREQUAL "NET")
        list(APPEND SOURCES
            lib/bus/iwm/connector_net.h lib/bus/iwm/connector_net.cpp
            lib/devrelay/service/TCPConnection.h lib/devrelay/service/TCPConnection.cpp
        )
    elseif(SLIP_PROTOCOL STREQUAL "COM")
        list(APPEND SOURCES
            lib/bus/iwm/connector_com.h lib/bus/iwm/connector_com.cpp
            lib/devrelay/service/COMConnection.h lib/devrelay/service/COMConnection.cpp
        )
    endif()

endif()

if(FUJINET_TARGET STREQUAL "COCO")
    list(APPEND SOURCES

    lib/bus/drivewire/drivewire.h lib/bus/drivewire/drivewire.cpp
    lib/bus/drivewire/FujiDWPacket.h lib/bus/drivewire/FujiDWPacket.cpp
    lib/hardware/BoIPChannel.h lib/hardware/BoIPChannel.cpp

    lib/device/drivewire/drivewireFuji.h lib/device/drivewire/drivewireFuji.cpp
    lib/device/drivewire/CoCoROMFormats.h
    lib/device/drivewire/disk.h lib/device/drivewire/disk.cpp
    lib/device/drivewire/printer.h lib/device/drivewire/printer.cpp
    lib/device/drivewire/printerlist.h lib/device/drivewire/printerlist.cpp
    lib/device/drivewire/drivewireClock.h lib/device/drivewire/drivewireClock.cpp

    )
endif()

if(FUJINET_TARGET STREQUAL "ADAM")
    # The adam bus/device/media sources include each other by bare filename.
    # APPEND (after the base lib/device, lib/bus, lib/media) so shared names like
    # disk.h / network.h / printer.h still resolve to the base platform-dispatch
    # headers, while adam-only names (adamFuji.h, keyboard.h, ...) resolve here.
    list(APPEND INCLUDE_DIRS lib/bus/adamnet lib/device/adamnet)

    list(APPEND SOURCES

    lib/printer-emulator/coleco_printer.h lib/printer-emulator/coleco_printer.cpp

    lib/media/disk/AdamCart.h lib/media/disk/AdamCart.cpp

    lib/bus/adamnet/adamnet.h lib/bus/adamnet/adamnet.cpp
    lib/bus/adamnet/AdamNetPhase.h lib/bus/adamnet/AdamNetPhase.cpp
    lib/bus/adamnet/FujiAdamPacket.h lib/bus/adamnet/FujiAdamPacket.cpp
    lib/hardware/BoIPChannel.h lib/hardware/BoIPChannel.cpp

    lib/device/adamnet/adamFuji.h lib/device/adamnet/adamFuji.cpp
    lib/device/adamnet/adamClock.h lib/device/adamnet/adamClock.cpp
    lib/device/adamnet/disk.h lib/device/adamnet/disk.cpp lib/device/adamnet/mediatype.h
    lib/device/adamnet/keyboard.h lib/device/adamnet/keyboard.cpp
    lib/device/adamnet/adamNetwork.h lib/device/adamnet/adamNetwork.cpp
    lib/device/adamnet/printer.h lib/device/adamnet/printer.cpp
    lib/device/adamnet/printerlist.h lib/device/adamnet/printerlist.cpp

    )
endif()

if(FUJINET_TARGET STREQUAL "RS232")
    list(APPEND SOURCES

    lib/bus/rs232/rs232.h lib/bus/rs232/rs232.cpp
    lib/hardware/BoIPChannel.h lib/hardware/BoIPChannel.cpp

    lib/media/disk/BlockMedia.h lib/media/disk/BlockMedia.cpp
    lib/media/disk/DiskMedia.h lib/media/disk/DiskMedia.cpp

    lib/device/rs232/rs232Clock.cpp lib/device/rs232/rs232Clock.h
    lib/device/rs232/disk.cpp lib/device/rs232/disk.h
    lib/device/rs232/modem.cpp lib/device/rs232/modem.h
    lib/device/rs232/rs232Network.cpp lib/device/rs232/rs232Network.h
    lib/device/rs232/printer.cpp lib/device/rs232/printer.h
    lib/device/rs232/printerlist.cpp lib/device/rs232/printerlist.h
    lib/device/rs232/rs232Fuji.cpp lib/device/rs232/rs232Fuji.h
    lib/device/rs232/RS232ROMFormats.h

    lib/printer-emulator/heathkit_h25.h lib/printer-emulator/heathkit_h25.cpp

    )
endif()

if(FUJINET_TARGET STREQUAL "LYNX")
    # ComLynx headers use bare names, so add their directories after the
    # platform-dispatch directories used by the common source list.
    list(APPEND INCLUDE_DIRS lib/bus/comlynx lib/device/comlynx components/lz4/lib)

    list(APPEND SOURCES

    lib/bus/comlynx/comlynx.h lib/bus/comlynx/comlynx.cpp
    lib/bus/comlynx/FujiLynxPacket.h lib/bus/comlynx/FujiLynxPacket.cpp
    lib/hardware/BoIPChannel.h lib/hardware/BoIPChannel.cpp

    lib/device/comlynx/disk.cpp lib/device/comlynx/disk.h
    lib/device/comlynx/lynxFuji.cpp lib/device/comlynx/lynxFuji.h
    lib/device/comlynx/netstream.cpp lib/device/comlynx/netstream.h
    lib/device/comlynx/lynxNetwork.cpp lib/device/comlynx/lynxNetwork.h
    lib/device/comlynx/printer.cpp lib/device/comlynx/printer.h
    lib/device/comlynx/printerlist.cpp lib/device/comlynx/printerlist.h
    lib/device/comlynx/redeye.cpp lib/device/comlynx/redeye.h

    lib/printer-emulator/coleco_printer.h lib/printer-emulator/coleco_printer.cpp

    components/lz4/lib/lz4.h components/lz4/lib/lz4.c
    )
endif()

if(FUJINET_TARGET STREQUAL "IEC")
    # Appended after the platform-dispatch directories, as for LYNX and ADAM, so shared names
    # such as printer.h still resolve to the dispatch headers.
    list(APPEND INCLUDE_DIRS lib/bus/iec lib/device/iec lib/meatloaf lib/media/cbm)

    list(APPEND SOURCES

    lib/bus/iec/iec.h lib/bus/iec/iec.cpp
    lib/bus/iec/IECConfig.h lib/bus/iec/IEChost.h
    lib/bus/iec/IECBusHandler.h lib/bus/iec/IECBusHandler.cpp
    lib/bus/iec/IECDevice.h lib/bus/iec/IECDevice.cpp
    lib/bus/iec/IECFileDevice.h lib/bus/iec/IECFileDevice.cpp
    lib/bus/iec/FujiIECPacket.h lib/bus/iec/FujiIECPacket.cpp
    lib/bus/iec/virtualDevice.h lib/bus/iec/virtualDevice.cpp
    lib/bus/iec/NetIEC.h lib/bus/iec/NetIEC.cpp
    lib/hardware/BoIPChannel.h lib/hardware/BoIPChannel.cpp

    lib/media/cbm/mediaType.h lib/media/cbm/mediaType.cpp
    lib/media/cbm/BlankImage.h lib/media/cbm/BlankImage.cpp

    # Meatloaf without its HTTP, TNFS, CommodoreServer and ML: file systems, which need ESP-IDF
    lib/meatloaf/meatloaf.h lib/meatloaf/meatloaf.cpp
    lib/meatloaf/meat_media.h lib/meatloaf/meat_media.cpp
    lib/meatloaf/meat_buffer.h
    lib/meatloaf/device/flash.h lib/meatloaf/device/flash.cpp
    lib/meatloaf/device/fnfile.h lib/meatloaf/device/fnfile.cpp
    lib/meatloaf/disk/d64.h lib/meatloaf/disk/d64.cpp
    lib/meatloaf/file/p00.h lib/meatloaf/file/p00.cpp
    lib/meatloaf/tape/t64.h lib/meatloaf/tape/t64.cpp
    lib/meatloaf/tape/tcrt.h lib/meatloaf/tape/tcrt.cpp
    lib/meatloaf/wrappers/iec_buffer.h lib/meatloaf/wrappers/iec_buffer.cpp

    lib/printer-emulator/commodoremps803.h lib/printer-emulator/commodoremps803.cpp

    lib/device/iec/iecFuji.h lib/device/iec/iecFuji.cpp
    lib/device/iec/drive.h lib/device/iec/drive.cpp
    lib/device/iec/iecNetwork.h lib/device/iec/iecNetwork.cpp
    lib/device/iec/iecClock.h lib/device/iec/iecClock.cpp
    lib/device/iec/printer.h lib/device/iec/printer.cpp
    lib/device/iec/printerlist.h lib/device/iec/printerlist.cpp
    lib/device/iec/modem.h lib/device/iec/modem.cpp
    lib/device/iec/cpm.h lib/device/iec/cpm.cpp

    )
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    set(SOURCES ${SOURCES} lib/compat/win32_uname.c)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    # strlcpy and strlcat are part of stdlib on mac
else()
    # compile strlcpy and strlcat (from OpenBSD)
    set(SOURCES ${SOURCES} lib/compat/strlcat.c lib/compat/strlcpy.c)
endif()

add_executable(fujinet ${SOURCES})

# Explicitly link dl for Linux (needed for dlopen/dlsym/dlclose)
if(UNIX AND NOT APPLE)
    target_link_libraries(fujinet dl)
endif()

# Libraries
# build and link static libs
option(BUILD_SHARED_LIBS "Build shared libraries" OFF)

# # OpenSSL
# if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
#     set(OPENSSL_ROOT_DIR /usr/local/opt/openssl)
#     set(OPENSSL_USE_STATIC_LIBS TRUE) # set this before adding libsmb2
# endif()
# find_package(OpenSSL REQUIRED)
# set(CRYPTO_LIBS OpenSSL::SSL OpenSSL::Crypto)
# target_include_directories(fujinet PRIVATE ${INCLUDE_DIRS} ${OPENSSL_INCLUDE_DIR})

# Mbed TLS
# https://github.com/Mbed-TLS/mbedtls
# Prefer 3.x and accept 2.x, but reject 4.x: it removed the low-level headers (entropy.h,
# ctr_drbg.h, sha256.h, ...) that mongoose's MG_TLS=1 backend needs, split crypto out into
# TF-PSA-Crypto that CRYPTO_LIBS below does not model, and is not a CI-tested configuration.

# 3.x/4.x keep the version macros in build_info.h, 2.x in version.h.
function(_fn_mbedtls_version _inc _out_major _out_ver)
    set(_ver "")
    foreach(_hdr build_info.h version.h)
        if(NOT _ver AND EXISTS "${_inc}/mbedtls/${_hdr}")
            file(STRINGS "${_inc}/mbedtls/${_hdr}" _lines
                 REGEX "^[ \t]*#[ \t]*define[ \t]+MBEDTLS_VERSION_STRING[ \t]+\"[0-9]")
            if(_lines)
                list(GET _lines 0 _line)
                string(REGEX REPLACE "^[^\"]*\"([0-9.]+)\".*$" "\\1" _ver "${_line}")
            endif()
        endif()
    endforeach()
    string(REGEX MATCH "^[0-9]+" _major "${_ver}")
    set(${_out_major} "${_major}" PARENT_SCOPE)
    set(${_out_ver} "${_ver}" PARENT_SCOPE)
endfunction()

# Candidate "include|lib" pairs, most preferred first. Pairs rather than one root because
# distros ship the side-by-side 3.x with split prefixes (Arch: /usr/include/mbedtls3 + /usr/lib/mbedtls3).
set(_MBEDTLS_CANDIDATES "")
if(MBEDTLS_INCLUDE_DIR AND MBEDTLS_LIBRARY_DIR)
    list(APPEND _MBEDTLS_CANDIDATES "${MBEDTLS_INCLUDE_DIR}|${MBEDTLS_LIBRARY_DIR}")
endif()
foreach(_root ${MBEDTLS_ROOT_DIR} $ENV{MBEDTLS_ROOT_DIR})
    if(_root)
        list(APPEND _MBEDTLS_CANDIDATES "${_root}/include|${_root}/lib" "${_root}|${_root}")
    endif()
endforeach()

# An explicit override is authoritative - do not silently fall through to another install.
set(_MBEDTLS_EXPLICIT "${_MBEDTLS_CANDIDATES}")

if(DEFINED ENV{PROGRAMFILES})
    list(APPEND _MBEDTLS_CANDIDATES "$ENV{PROGRAMFILES}/libmbedtls/include|$ENV{PROGRAMFILES}/libmbedtls/lib")
endif()
foreach(_prefix /usr /usr/local)
    list(APPEND _MBEDTLS_CANDIDATES "${_prefix}/include/mbedtls3|${_prefix}/lib/mbedtls3")
    if(CMAKE_LIBRARY_ARCHITECTURE)
        list(APPEND _MBEDTLS_CANDIDATES
             "${_prefix}/include/mbedtls3|${_prefix}/lib/${CMAKE_LIBRARY_ARCHITECTURE}/mbedtls3")
    endif()
endforeach()
foreach(_brew $ENV{HOMEBREW_PREFIX} /opt/homebrew /usr/local)
    if(_brew)
        list(APPEND _MBEDTLS_CANDIDATES "${_brew}/opt/mbedtls@3/include|${_brew}/opt/mbedtls@3/lib")
    endif()
endforeach()

if(_MBEDTLS_EXPLICIT)
    set(_MBEDTLS_CANDIDATES "${_MBEDTLS_EXPLICIT}")
endif()

# Probe into plain variables so a warm build/ cache cannot pin a previously found version.
set(_MBEDTLS_MAJOR "")
set(_MBEDTLS_VER "")
set(_MBEDTLS_INC "")
set(_MBEDTLS_LIB "")
set(_MBEDTLS_NOTE "")
foreach(_cand ${_MBEDTLS_CANDIDATES})
    string(REPLACE "|" ";" _pair "${_cand}")
    list(GET _pair 0 _inc)
    list(GET _pair 1 _lib)
    if(EXISTS "${_inc}/mbedtls/ssl.h" AND EXISTS "${_lib}/libmbedtls.a")
        _fn_mbedtls_version("${_inc}" _major _ver)
        if(_major STREQUAL "3")
            set(_MBEDTLS_MAJOR 3)
            set(_MBEDTLS_VER "${_ver}")
            set(_MBEDTLS_INC "${_inc}")
            set(_MBEDTLS_LIB "${_lib}")
            break()
        elseif(_major STREQUAL "2" AND NOT _MBEDTLS_MAJOR)
            set(_MBEDTLS_MAJOR 2)   # usable, but keep looking for a 3.x
            set(_MBEDTLS_VER "${_ver}")
            set(_MBEDTLS_INC "${_inc}")
            set(_MBEDTLS_LIB "${_lib}")
        elseif(_major AND NOT _MBEDTLS_REJECTED)
            set(_MBEDTLS_REJECTED "${_ver}")   # remembered only to report it accurately
            set(_MBEDTLS_REJECTED_INC "${_inc}")
        endif()
    endif()
endforeach()

# No side-by-side package matched: fall back to the default system search paths.
if(NOT _MBEDTLS_MAJOR AND NOT _MBEDTLS_EXPLICIT)
    find_path(_MBEDTLS_SYS_INC mbedtls/ssl.h PATH_SUFFIXES include)
    find_library(_MBEDTLS_SYS_LIB libmbedtls.a)
    if(_MBEDTLS_SYS_INC AND _MBEDTLS_SYS_LIB)
        _fn_mbedtls_version("${_MBEDTLS_SYS_INC}" _MBEDTLS_MAJOR _MBEDTLS_VER)
        set(_MBEDTLS_INC "${_MBEDTLS_SYS_INC}")
        get_filename_component(_MBEDTLS_LIB "${_MBEDTLS_SYS_LIB}" PATH)
    endif()
endif()

# Nothing usable, but we saw an unsupported version - report that instead of "not found".
if(NOT _MBEDTLS_MAJOR AND _MBEDTLS_REJECTED)
    set(_MBEDTLS_VER "${_MBEDTLS_REJECTED}")
    string(REGEX MATCH "^[0-9]+" _MBEDTLS_MAJOR "${_MBEDTLS_REJECTED}")
    set(_MBEDTLS_INC "${_MBEDTLS_REJECTED_INC}")
endif()

if(NOT _MBEDTLS_MAJOR)
    message(FATAL_ERROR
        "Mbed TLS not found. Install the 3.x development package:\n"
        "    Arch:   pacman -S mbedtls3\n"
        "    Debian: apt install libmbedtls-dev\n"
        "    macOS:  brew install mbedtls@3\n"
        "  or point the build at it with -DMBEDTLS_ROOT_DIR=<prefix>")
elseif(_MBEDTLS_MAJOR GREATER 3)
    message(FATAL_ERROR
        "Found unsupported Mbed TLS ${_MBEDTLS_VER} in ${_MBEDTLS_INC}.\n"
        "  4.x removed the headers mongoose (MG_TLS=1) needs and split crypto into TF-PSA-Crypto.\n"
        "  Install 3.x alongside it - it is then picked up automatically:\n"
        "    Arch:   pacman -S mbedtls3\n"
        "    macOS:  brew install mbedtls@3\n"
        "  or point the build at a 3.x prefix with -DMBEDTLS_ROOT_DIR=<prefix>")
elseif(_MBEDTLS_MAJOR EQUAL 2)
    # Usable, so note it in the summary below rather than warning on every configure.
    set(_MBEDTLS_NOTE " (3.x is preferred)")
endif()

foreach(_l mbedx509 mbedcrypto)
    if(NOT EXISTS "${_MBEDTLS_LIB}/lib${_l}.a")
        message(FATAL_ERROR "Mbed TLS in ${_MBEDTLS_LIB} is missing lib${_l}.a")
    endif()
endforeach()

set(MBEDTLS_VERSION "${_MBEDTLS_VER}" CACHE INTERNAL "Detected Mbed TLS version" FORCE)
set(MBEDTLS_VERSION_MAJOR "${_MBEDTLS_MAJOR}" CACHE INTERNAL "Detected Mbed TLS major version" FORCE)
# Plain variables, not cache: publishing these would look like a user override on the next
# configure and would pin the build to whatever was found first.
set(MBEDTLS_INCLUDE_DIR "${_MBEDTLS_INC}")
set(MBEDTLS_LIBRARY_DIR "${_MBEDTLS_LIB}")
set(MBEDTLS_STATIC_LIB    "${_MBEDTLS_LIB}/libmbedtls.a"    CACHE FILEPATH "Mbed TLS libmbedtls.a" FORCE)
set(MBEDX509_STATIC_LIB   "${_MBEDTLS_LIB}/libmbedx509.a"   CACHE FILEPATH "Mbed TLS libmbedx509.a" FORCE)
set(MBEDCRYPTO_STATIC_LIB "${_MBEDTLS_LIB}/libmbedcrypto.a" CACHE FILEPATH "Mbed TLS libmbedcrypto.a" FORCE)

set(CRYPTO_LIBS ${MBEDTLS_STATIC_LIB} ${MBEDX509_STATIC_LIB} ${MBEDCRYPTO_STATIC_LIB})
# Empty stubs in distro packages, but real code in a source build with Everest/p256-m enabled.
foreach(_extra libeverest.a libp256m.a)
    if(EXISTS "${_MBEDTLS_LIB}/${_extra}")
        list(APPEND CRYPTO_LIBS "${_MBEDTLS_LIB}/${_extra}")
    endif()
endforeach()

message("***************** Mbed TLS *****************")
message("MBEDTLS_VERSION=${MBEDTLS_VERSION}${_MBEDTLS_NOTE}")
message("MBEDTLS_INCLUDE_DIR=${MBEDTLS_INCLUDE_DIR}")
message("MBEDTLS_STATIC_LIB=${MBEDTLS_STATIC_LIB}")
message("MBEDX509_STATIC_LIB=${MBEDX509_STATIC_LIB}")
message("MBEDCRYPTO_STATIC_LIB=${MBEDCRYPTO_STATIC_LIB}")
message("********************************************")

if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    # required for certificate enumeration on windows
    target_link_libraries(fujinet crypt32)
endif()


target_include_directories(fujinet PRIVATE ${INCLUDE_DIRS} ${MBEDTLS_INCLUDE_DIR})
target_link_libraries(fujinet ${CRYPTO_LIBS})

if(DEFINED USE_LIBSERIAL)
    pkg_search_module(LIBSERIALPORT REQUIRED libserialport)
    target_include_directories(fujinet PRIVATE ${LIBSERIALPORT_INCLUDE_DIRS})
    target_link_libraries(fujinet ${LIBSERIALPORT_LIBRARIES})
    target_compile_options(fujinet PRIVATE ${LIBSERIALPORT_CFLAGS_OTHER})
endif()

# cJSON library
# https://github.com/DaveGamble/cJSON
set(ENABLE_CJSON_UTILS ON CACHE BOOL "Enable building the cJSON_Utils library.")
set(ENABLE_CJSON_TEST OFF CACHE BOOL "Enable building cJSON test")
# set(CJSON_OVERRIDE_BUILD_SHARED_LIBS ON CACHE BOOL "Override BUILD_SHARED_LIBS with CJSON_BUILD_SHARED_LIBS")
# set(CJSON_BUILD_SHARED_LIBS OFF CACHE BOOL "Overrides BUILD_SHARED_LIBS if CJSON_OVERRIDE_BUILD_SHARED_LIBS is enabled")
add_subdirectory(components_pc/cJSON)
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    #add_link_options("-fstack-protector") # requires newer cmake
    set(CMAKE_EXE_LINKER_FLAGS "-fstack-protector") # works with old cmake
    #target_link_libraries(fujinet ssp) # it seems above linker option is not enough
endif()

# Libsmb2
# https://github.com/sahlberg/libsmb2
add_subdirectory(components_pc/libsmb2)

# libssh
# https://www.libssh.org/
# - FujiNet (platfomio/ESP32) port
# add_subdirectory(lib/libssh)
# - Regular elease
add_subdirectory(components_pc/libssh)

# libnfs
# https://github.com/sahlberg/libnfs
add_subdirectory(components_pc/libnfs)

# Gumbo (pure-C HTML5 parser) backing components/gumbo-query (CSS selectors) for FNHTML.
file(GLOB GUMBO_SOURCES ${CMAKE_SOURCE_DIR}/components/gumbo/*.c)
add_library(gumbo_fn STATIC ${GUMBO_SOURCES})
target_include_directories(gumbo_fn PUBLIC ${CMAKE_SOURCE_DIR}/components/gumbo)
target_compile_options(gumbo_fn PRIVATE -w) # vendored third-party; suppress its warnings

# TJpgDec R0.01b and miniz (tinfl only) for lib/image; the ESP32 uses the ROM copies.
add_library(tjpgd_fn STATIC ${CMAKE_SOURCE_DIR}/components_pc/tjpgd/tjpgd.c)
target_include_directories(tjpgd_fn PUBLIC ${CMAKE_SOURCE_DIR}/components_pc/tjpgd)
target_compile_options(tjpgd_fn PRIVATE -w)
add_library(miniz_fn STATIC ${CMAKE_SOURCE_DIR}/components_pc/miniz/miniz.c)
target_include_directories(miniz_fn PUBLIC ${CMAKE_SOURCE_DIR}/components_pc/miniz)
target_compile_definitions(miniz_fn PRIVATE
    MINIZ_NO_ARCHIVE_APIS MINIZ_NO_ARCHIVE_WRITING_APIS MINIZ_NO_STDIO MINIZ_NO_TIME
    MINIZ_NO_DEFLATE_APIS MINIZ_NO_ZLIB_APIS)
target_compile_options(miniz_fn PRIVATE -w)

# The packet bytes must match the ESP32 build's, so no fused multiply-add.
file(GLOB IMAGE_SOURCES
    ${CMAKE_SOURCE_DIR}/lib/image/*.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/atari/*.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/coco/*.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/apple/*.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/msdos/*.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/tms9918/*.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/v9938/*.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/zxspectrum/*.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/c64/*.cpp)
set_source_files_properties(${IMAGE_SOURCES} PROPERTIES COMPILE_OPTIONS -ffp-contract=off)

# afpfs-ng (AFP client), built from the ESP component's sources. The gcrypt
# shim under esp32/ is portable and stands in for libgcrypt here too.
file(GLOB AFPFS_SOURCES ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/*.c)
add_library(afpfs_fn STATIC
    ${AFPFS_SOURCES}
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/esp32/gcrypt.c
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/esp32/cast5.c
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/esp32/des.c
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/esp32/afp_random.c
)
target_include_directories(afpfs_fn
    PUBLIC
        ${CMAKE_SOURCE_DIR}/components/afpfs-ng
        ${CMAKE_SOURCE_DIR}/components/afpfs-ng/include
    PRIVATE
        ${CMAKE_SOURCE_DIR}/components/afpfs-ng/esp32
        ${MBEDTLS_INCLUDE_DIR}
)
set_property(TARGET afpfs_fn PROPERTY C_STANDARD 17) # unprototyped and K&R functions, which C23 dropped
target_compile_options(afpfs_fn PRIVATE -w) # vendored third-party; suppress its warnings
target_compile_definitions(afpfs_fn PRIVATE AFPFS_POLL_LOOP) # the host owns its signal handlers
target_link_libraries(afpfs_fn PUBLIC ${MBEDCRYPTO_STATIC_LIB} pthread)
if(WIN32)
    target_sources(afpfs_fn PRIVATE ${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.c)
    target_include_directories(afpfs_fn BEFORE PRIVATE
        ${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32
        ${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/include
    )
    target_compile_options(afpfs_fn PRIVATE
        "SHELL:-include \"${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.h\"")
    target_link_libraries(afpfs_fn PUBLIC ws2_32 bcrypt)
endif()

# lib/afp's C bridge: the only file that sees afpfs-ng's headers. afpfs_fn is
# linked PRIVATE so those headers stay off everyone else's include path.
add_library(afp_bridge STATIC ${CMAKE_SOURCE_DIR}/lib/afp/AFPBridge.c)
target_include_directories(afp_bridge PUBLIC ${CMAKE_SOURCE_DIR}/lib/afp)
target_link_libraries(afp_bridge PRIVATE afpfs_fn)
if(WIN32)
    target_include_directories(afp_bridge BEFORE PRIVATE
        ${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32
        ${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/include
    )
    target_compile_options(afp_bridge PRIVATE
        "SHELL:-include \"${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.h\"")
endif()

target_link_libraries(fujinet pthread expat cjson cjson_utils smb2 ssh nfs gumbo_fn tjpgd_fn miniz_fn afp_bridge)

if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    target_link_libraries(fujinet ws2_32 bcrypt)
endif()

# Version file
# run build_version_pc.py to generate ${CMAKE_BINARY_DIR}/include/build_version.h
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/include")
add_custom_target(build_version
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMAND python build_version_pc.py "${CMAKE_SOURCE_DIR}/include/version.h" "${CMAKE_BINARY_DIR}/include/build_version.h"
    BYPRODUCTS "${CMAKE_BINARY_DIR}/include/build_version.h"
    COMMENT "Create build_version.h file"
    VERBATIM
)
add_dependencies(fujinet build_version)
target_include_directories(fujinet PRIVATE "${CMAKE_BINARY_DIR}/include")

# WebUI
# "build_webui" target
# Everything build_webui.py reads
file(GLOB_RECURSE WEBUI_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/data/common/*"
    "${CMAKE_SOURCE_DIR}/data/fonts/*"
    "${CMAKE_SOURCE_DIR}/data/webui/*"
    "${CMAKE_SOURCE_DIR}/data/fs/*"
    "${CMAKE_SOURCE_DIR}/data/boards/*.yaml"
)
# Stamp, not BUILD_DATA_DIR, as OUTPUT: editing a file does not change its
# directory's timestamp, and the script wipes BUILD_DATA_DIR on every run.
set(WEBUI_STAMP "${CMAKE_BINARY_DIR}/build_webui.stamp")

add_custom_command(
    OUTPUT "${WEBUI_STAMP}"
    DEPENDS build_webui.py
      ${WEBUI_SOURCES}
      # Touched by each re-configure, so a deleted file also triggers a rebuild
      "${CMAKE_BINARY_DIR}/CMakeFiles/cmake.verify_globs"
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMAND ${CMAKE_COMMAND} -E env
      FUJINET_BUILD_BOARD=${FUJINET_BUILD_BOARD}
      FUJINET_BUILD_PLATFORM=${FUJINET_BUILD_PLATFORM}
      BUILD_DATA_DIR=${BUILD_DATA_DIR}
      python3 build_webui.py
    COMMAND ${CMAKE_COMMAND} -E touch "${WEBUI_STAMP}"
    COMMENT "Generating web UI"
)
add_custom_target(build_webui DEPENDS "${WEBUI_STAMP}")

# "dist" target
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    add_custom_target(dist
        COMMENT "Preparing dist directory"
        COMMAND ${CMAKE_COMMAND} -E make_directory dist
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/distfiles dist
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:fujinet> dist
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${BUILD_DATA_DIR} dist/data
        # DLL's TODO how to make this using cmake?
        COMMAND ldd $<TARGET_FILE:fujinet> | grep -v -i '/windows'
        | awk '{print $$3}' | xargs -I {} cp -p {} dist
    )
else()
    add_custom_target(dist
        COMMENT "Preparing dist directory"
        COMMAND ${CMAKE_COMMAND} -E make_directory dist
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/distfiles dist
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:fujinet> dist
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${BUILD_DATA_DIR} dist/data
        COMMAND ${CMAKE_COMMAND} -E remove dist/run-fujinet.bat
        COMMAND ${CMAKE_COMMAND} -E remove dist/run-fujinet.ps1
    )
endif()
add_dependencies(dist fujinet)
add_dependencies(dist build_webui)

# include dist cleanup in "clean" target
set_property(
    DIRECTORY APPEND PROPERTY ADDITIONAL_CLEAN_FILES dist
)
# include data cleanup in "clean" target
set_property(
    DIRECTORY APPEND PROPERTY ADDITIONAL_CLEAN_FILES ${BUILD_DATA_DIR}
)
set_property(
    DIRECTORY APPEND PROPERTY ADDITIONAL_CLEAN_FILES "${WEBUI_STAMP}"
)
set_property(
    DIRECTORY APPEND PROPERTY ADDITIONAL_CLEAN_FILES "${CMAKE_BINARY_DIR}/include"
)
