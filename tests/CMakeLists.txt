cmake_minimum_required(VERSION 3.16)

add_executable(fujibuspacket_tests
    FujiBusPacketTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/FujiBusPacket.cpp
)

target_include_directories(fujibuspacket_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/      # for debug.h, etc.
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/bus/
    ${CMAKE_SOURCE_DIR}/components_pc/
)

target_link_libraries(fujibuspacket_tests PRIVATE
)

add_test(NAME fujibuspacket_tests COMMAND fujibuspacket_tests)

# ------------------------------------------------------------------------------
# lib/bus/iec/FujiIECPacket: a command's params and data, with and without a
# payload. BUILD_IEC is the whole-file guard on the unit under test.
# ------------------------------------------------------------------------------
add_executable(fujiiecpacket_tests
    FujiIECPacketTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/iec/FujiIECPacket.cpp
)

target_compile_definitions(fujiiecpacket_tests PRIVATE BUILD_IEC)

target_include_directories(fujiiecpacket_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/bus/
    ${CMAKE_SOURCE_DIR}/components_pc/
)

add_test(NAME fujiiecpacket_tests COMMAND fujiiecpacket_tests)

# ------------------------------------------------------------------------------
# lib/bus/DaisyChain: device-ID rotation behind the disk swap. Pure code; the
# test supplies its own empty virtualDevice.
# ------------------------------------------------------------------------------
add_executable(daisychain_tests
    DaisyChainTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/DaisyChain.cpp
)

target_include_directories(daisychain_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/bus/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

add_test(NAME daisychain_tests COMMAND daisychain_tests)

# ------------------------------------------------------------------------------
# UTF-8 / HTML-entity folding to ASCII. fn_sanitize is deliberately free of any
# parser or protocol dependency, so the entity tables and the transliteration
# edge cases are pinned here rather than on hardware.
# ------------------------------------------------------------------------------
add_executable(fn_sanitize_tests
    FnSanitizeTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/fntext/fn_sanitize.cpp
)

target_include_directories(fn_sanitize_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

add_test(NAME fn_sanitize_tests COMMAND fn_sanitize_tests)

# ------------------------------------------------------------------------------
# Character-set transcoding (lib/charset): the generated tables round-trip, the
# UTF-8 edge cases, and agreement with the older fn_sanitize and U8Char mappings
# that callers will migrate from.
# ------------------------------------------------------------------------------
add_executable(charset_tests
    CharsetTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/charset/charset.cpp
    ${CMAKE_SOURCE_DIR}/lib/charset/charset_tables.cpp
    ${CMAKE_SOURCE_DIR}/lib/charset/transcoder.cpp
    ${CMAKE_SOURCE_DIR}/lib/fntext/fn_sanitize.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
)

target_include_directories(charset_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

add_test(NAME charset_tests COMMAND charset_tests)

# ------------------------------------------------------------------------------
# PeoplesUrlParser, including getFilePath() for file-name paths (#1790).
# Its utils dependencies need MbedTLS crypto and the same compat sources and
# libraries as the fujinet executable. ftp_stream_tests links them too.
# ------------------------------------------------------------------------------
add_library(url_parser_utils STATIC
    samStub.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(url_parser_utils PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
    )
endif()

target_include_directories(url_parser_utils PUBLIC
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${MBEDTLS_INCLUDE_DIR}
)

target_link_libraries(url_parser_utils PUBLIC ${MBEDCRYPTO_STATIC_LIB})
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    target_include_directories(url_parser_utils PRIVATE
        ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h
    )
    target_link_libraries(url_parser_utils PUBLIC bcrypt)
endif()

add_executable(url_parser_tests PeoplesUrlParserTests.cpp)
target_include_directories(url_parser_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(url_parser_tests PRIVATE url_parser_utils)
add_test(NAME url_parser_tests COMMAND url_parser_tests)

# ------------------------------------------------------------------------------
# util_stoi(), the non-throwing std::stoi the modems parse ports with (#2040).
# Same sources as url_parser_utils: utils.cpp needs them to link.
# ------------------------------------------------------------------------------
add_executable(utils_tests
    UtilsTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_view_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(utils_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
    )
endif()

target_include_directories(utils_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
    ${MBEDTLS_INCLUDE_DIR}
)

target_link_libraries(utils_tests PRIVATE ${MBEDCRYPTO_STATIC_LIB})
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    target_include_directories(utils_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h
    )
    target_link_libraries(utils_tests PRIVATE bcrypt)
endif()

add_test(NAME utils_tests COMMAND utils_tests)

# ------------------------------------------------------------------------------
# The XPath-subset query engine. Split out of FNXML precisely so it can be
# driven here with a literal document and no NetworkProtocol behind it.
# ------------------------------------------------------------------------------
add_executable(fnxml_query_tests
    FnxmlQueryTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/fnxml/fnxml_query.cpp
    ${CMAKE_SOURCE_DIR}/lib/tinyxml2/tinyxml2.cpp
)

target_include_directories(fnxml_query_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/tinyxml2/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

add_test(NAME fnxml_query_tests COMMAND fnxml_query_tests)

# ------------------------------------------------------------------------------
# lib/fnjson: the text a JSON query returns.
# ------------------------------------------------------------------------------
add_executable(fnjson_tests
    FnJSONTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/fnjson/fnjson.cpp
    ${CMAKE_SOURCE_DIR}/lib/fntext/fn_sanitize.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
    ${CMAKE_SOURCE_DIR}/components_pc/cJSON/cJSON.c
    ${CMAKE_SOURCE_DIR}/components_pc/cJSON/cJSON_Utils.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(fnjson_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_include_directories(fnjson_tests BEFORE PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/tcp_harness/    # replaces bus.h
    ${CMAKE_SOURCE_DIR}/lib/fnjson/
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/config/
    ${CMAKE_SOURCE_DIR}/lib/device/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/        # doctest
    ${CMAKE_SOURCE_DIR}/components_pc/cJSON/
    ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h on Windows
    ${MBEDTLS_INCLUDE_DIR}
)
target_compile_definitions(fnjson_tests PRIVATE UNIT_TESTS)
target_compile_options(fnjson_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})
target_link_libraries(fnjson_tests PRIVATE ${CRYPTO_LIBS})
if(WIN32)
  target_link_libraries(fnjson_tests PRIVATE ws2_32 bcrypt)
endif()

add_test(NAME fnjson_tests COMMAND fnjson_tests)

# ------------------------------------------------------------------------------
# lib/image: the decoders, resampler and the indexed screen format, checked against
# golden packet CRCs. Links alone: no bus, network or config. The golden bytes assume no fused
# multiply-add, so -ffp-contract=off, as for the library itself.
# ------------------------------------------------------------------------------
add_library(image_lib STATIC
    ${CMAKE_SOURCE_DIR}/lib/image/Canvas.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/Dither.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/GIFDecoder.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/GrayMap.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/HardwarePalette.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/ImageConversion.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/ImageDecoder.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/ImageError.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/ImageMemory.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/ImageReader.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/ImageSpec.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/InverseColorMatcher.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/image_formats.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/IndexedFormat.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/AdaptivePaletteFormat.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/IndexedSettings.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/LevelHistogram.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/PackedRows.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/JPEGDecoder.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/JPEGHeader.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/JPEGMarker.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/EXIFOrientation.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/Orientation.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/JPEGReducedDecoder.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/MedianCut.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/CellFormat.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/PictureFit.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/PNGDecoder.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/PaletteQuantizer.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/Resampler.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/SpecSettings.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/SpecText.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/atari/AtariPalette.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/atari/VBXEFormat.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/apple/AppleFormat.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/apple/AppleHiresSink.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/apple/AppleLoresPalette.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/msdos/CGAFormat.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/msdos/CGAPalette.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/msdos/CGARows.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/msdos/VGAFormat.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/tms9918/TMS9918Screen.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/tms9918/TMS9918Palette.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/v9938/V9938Palette.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/v9938/Screen5Format.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/v9938/Screen8Format.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/zxspectrum/ZXSpectrumScreen.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/zxspectrum/ZXSpectrumPalette.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/c64/C64Screen.cpp
    ${CMAKE_SOURCE_DIR}/lib/image/c64/C64Palette.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_view_utils.cpp
)
target_include_directories(image_lib PUBLIC
    ${CMAKE_SOURCE_DIR}/include/         # global_types.h
    ${CMAKE_SOURCE_DIR}/lib/image/
    ${CMAKE_SOURCE_DIR}/lib/image/atari/
    ${CMAKE_SOURCE_DIR}/lib/image/coco/
    ${CMAKE_SOURCE_DIR}/lib/image/apple/
    ${CMAKE_SOURCE_DIR}/lib/image/msdos/
    ${CMAKE_SOURCE_DIR}/lib/image/tms9918/
    ${CMAKE_SOURCE_DIR}/lib/image/v9938/
    ${CMAKE_SOURCE_DIR}/lib/image/zxspectrum/
    ${CMAKE_SOURCE_DIR}/lib/image/c64/
    ${CMAKE_SOURCE_DIR}/lib/utils/
)
target_compile_options(image_lib PRIVATE -ffp-contract=off)
target_link_libraries(image_lib PUBLIC tjpgd_fn miniz_fn)

add_executable(image_tests ImageTests.cpp)
target_include_directories(image_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_compile_definitions(image_tests PRIVATE IMAGE_CORPUS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/image_corpus")
target_compile_options(image_tests PRIVATE -ffp-contract=off)
target_link_libraries(image_tests PRIVATE image_lib)

add_test(NAME image_tests COMMAND image_tests)

# The other platforms' screen presets, which a build of any platform can run.
add_executable(image_format_tests ImageFormatTests.cpp)
target_include_directories(image_format_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_compile_definitions(image_format_tests PRIVATE IMAGE_CORPUS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/image_corpus")
target_compile_options(image_format_tests PRIVATE -ffp-contract=off)
target_link_libraries(image_format_tests PRIVATE image_lib)

add_test(NAME image_format_tests COMMAND image_format_tests)

# ------------------------------------------------------------------------------
# Calendar date arithmetic and event-draft parsing. fn_time and calendar_draft
# are deliberately free of libc time functions and of any FujiNet dependency, so
# they link on their own - which is what makes the DST and parsing edge cases
# cheap to pin down here rather than on hardware.
# ------------------------------------------------------------------------------
add_executable(calendar_tests
    CalendarTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/fn_time.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/calendar_draft.cpp
)

target_include_directories(calendar_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

add_test(NAME calendar_tests COMMAND calendar_tests)

# ------------------------------------------------------------------------------
# QR code version and ECC selection. qrcode.c is plain C with no FujiNet
# dependency, so the capacity edges are pinned here rather than by scanning.
# ------------------------------------------------------------------------------
add_executable(qrcode_tests
    QRCodeTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/qrcode/qrcode.c
)

target_include_directories(qrcode_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

add_test(NAME qrcode_tests COMMAND qrcode_tests)

# ------------------------------------------------------------------------------
# Mail draft parsing and RFC822 assembly (compose / reply). mail_draft depends
# only on the standard library, so the EOL and threading edge cases are pinned
# here rather than on hardware.
# ------------------------------------------------------------------------------
add_executable(mail_tests
    MailDraftTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/mail_draft.cpp
)

target_include_directories(mail_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

add_test(NAME mail_tests COMMAND mail_tests)

# ------------------------------------------------------------------------------
# IMD (ImageDisk) core. Only lib/media/disk and doctest are on the include path, so a
# FujiNet or ESP32 header in IMDImage fails this build.
# ------------------------------------------------------------------------------
add_executable(imdimage_tests
    IMDImageTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/IMDImage.cpp
)

target_include_directories(imdimage_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

add_test(NAME imdimage_tests COMMAND imdimage_tests)

# The Media root class: its helpers, and who closes the file handle.

add_executable(media_tests
    MediaTests.cpp
    hostStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
)

# BUILD_COCO only for a FileHandler fnFile, which can count its closes.
target_compile_definitions(media_tests PRIVATE UNIT_TESTS)
target_compile_options(media_tests PRIVATE -U${FUJINET_BUILD_PLATFORM} -DBUILD_COCO)

target_include_directories(media_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(media_tests PRIVATE ws2_32)
endif()

add_test(NAME media_tests COMMAND media_tests)

# ------------------------------------------------------------------------------
# The disk formats, each opened from a real file. UNIT_TESTS is required -
# fujinet_pc.cmake puts -DDBUG2 on CMAKE_CXX_FLAGS, which turns on DEBUG, which
# makes debug.h pull in <utils.h> that we do not link here. FNIO_IS_STDIO pins
# fnFile to std::FILE instead of the whole FileSystem stack. Undefining the
# platform keeps media.h from pulling in its legacy disk headers.
# ------------------------------------------------------------------------------
add_executable(rawdisk_tests
    RawDiskTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/RawDisk.cpp
)

target_compile_definitions(rawdisk_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(rawdisk_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(rawdisk_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(rawdisk_tests PRIVATE ws2_32)
endif()

add_test(NAME rawdisk_tests COMMAND rawdisk_tests)

# The MSX-DOS floppy image writer, read back through RawDisk. The templates come from
# data/ under the working directory, which is the build tree.
add_executable(msxdiskimage_tests
    MSXDiskImageTests.cpp
    msxDiskStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/RawDisk.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/MSXDiskImage.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSPIFFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFileLocal.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(msxdiskimage_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_compile_definitions(msxdiskimage_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO FLASH_SPIFFS)
target_compile_options(msxdiskimage_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(msxdiskimage_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/hardware/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/config/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

add_test(NAME msxdiskimage_tests COMMAND msxdiskimage_tests
         WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

# The ImageDisk format through IMDImage.
add_executable(imddisk_tests
    IMDDiskTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/IMDImage.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/IMDDisk.cpp
)

target_compile_definitions(imddisk_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(imddisk_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(imddisk_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(imddisk_tests PRIVATE ws2_32)
endif()

add_test(NAME imddisk_tests COMMAND imddisk_tests)

# The Altair FDC+ format.
add_executable(altairdsk_tests
    AltairDSKTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/AltairDSK.cpp
)

target_compile_definitions(altairdsk_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(altairdsk_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(altairdsk_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(altairdsk_tests PRIVATE ws2_32)
endif()

add_test(NAME altairdsk_tests COMMAND altairdsk_tests)

# The Apple II sector image, opened from a real file; its host opens files for
# the high-score writes.
add_executable(apple2mg_tests
    Apple2MGTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/Apple2MG.cpp
)

target_compile_definitions(apple2mg_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(apple2mg_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(apple2mg_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(apple2mg_tests PRIVATE ws2_32)
endif()

add_test(NAME apple2mg_tests COMMAND apple2mg_tests)

# The Atari ATR image, opened from a real file; its host opens files for the
# high-score writes.
add_executable(atrmedia_tests
    ATRMediaTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/ATRMedia.cpp
)

target_compile_definitions(atrmedia_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(atrmedia_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(atrmedia_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(atrmedia_tests PRIVATE ws2_32)
endif()

add_test(NAME atrmedia_tests COMMAND atrmedia_tests)

# Block images presented as tracks, tried on ATR images in real files.
add_executable(tracktranslator_tests
    TrackTranslatorTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/ATRMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/TrackTranslator.cpp
)

target_compile_definitions(tracktranslator_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(tracktranslator_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(tracktranslator_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(tracktranslator_tests PRIVATE ws2_32)
endif()

add_test(NAME tracktranslator_tests COMMAND tracktranslator_tests)

# The Atari XEX program served as a disk; its bootloader comes from a stub fnSystem.
add_executable(xexmedia_tests
    XEXMediaTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/XEXMedia.cpp
)

target_compile_definitions(xexmedia_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(xexmedia_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(xexmedia_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/hardware/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(xexmedia_tests PRIVATE ws2_32)
endif()

add_test(NAME xexmedia_tests COMMAND xexmedia_tests)

# The Atari ATX image, opened from a real file.
add_executable(atxmedia_tests
    ATXMediaTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/ATXMedia.cpp
)

target_compile_definitions(atxmedia_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(atxmedia_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(atxmedia_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/hardware/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(atxmedia_tests PRIVATE ws2_32)
endif()

add_test(NAME atxmedia_tests COMMAND atxmedia_tests)

# The Macintosh volume, drive, and DiskCopy 4.2 images an HD20 reads.
add_executable(hd20media_tests
    HD20MediaTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/HD20Media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskCopy42Media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/MacDriveMedia.cpp
)

target_compile_definitions(hd20media_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(hd20media_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(hd20media_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(hd20media_tests PRIVATE ws2_32)
endif()

add_test(NAME hd20media_tests COMMAND hd20media_tests)

# The Apple II disks a Disk II reads as tracks.
add_executable(fluxmedia_tests
    FluxMediaTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/Apple2MG.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/AppleGCRCodec.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/FluxMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/WOZImage.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/GCRTranslator.cpp
)

target_compile_definitions(fluxmedia_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(fluxmedia_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(fluxmedia_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(fluxmedia_tests PRIVATE ws2_32)
endif()

add_test(NAME fluxmedia_tests COMMAND fluxmedia_tests)

# The Mac 3.5" floppy's media, read as tracks.
add_executable(disk35media_tests
    Disk35MediaTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/HD20Media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskCopy42Media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/AppleGCRCodec.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/FluxMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/MOOFMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/Disk35Translator.cpp
)

target_compile_definitions(disk35media_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(disk35media_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(disk35media_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(disk35media_tests PRIVATE ws2_32)
endif()

add_test(NAME disk35media_tests COMMAND disk35media_tests)

# The Coleco ADAM DDP and DSK media.
add_executable(adammedia_tests
    AdamMediaTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/AdamDDP.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/AdamDSK.cpp
)

target_compile_definitions(adammedia_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(adammedia_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(adammedia_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(adammedia_tests PRIVATE ws2_32)
endif()

add_test(NAME adammedia_tests COMMAND adammedia_tests)

# The TRS-80 Model I JV1 format.
add_executable(jv1disk_tests
    JV1DiskTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/JV1Disk.cpp
)

target_compile_definitions(jv1disk_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(jv1disk_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(jv1disk_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

if(WIN32)
    target_link_libraries(jv1disk_tests PRIVATE ws2_32)
endif()

add_test(NAME jv1disk_tests COMMAND jv1disk_tests)

# ------------------------------------------------------------------------------
# The Commodore blank images NEW DISK writes. BUILD_IEC is the whole-file guard on
# the media sources, and mediaType.cpp supplies the extension check. See imdimage_tests
# above for UNIT_TESTS/FNIO_IS_STDIO.
# ------------------------------------------------------------------------------
add_executable(blankimage_tests
    BlankImageTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/cbm/BlankImage.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/cbm/mediaType.cpp
)

target_compile_definitions(blankimage_tests PRIVATE BUILD_IEC UNIT_TESTS FNIO_IS_STDIO)

target_include_directories(blankimage_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/      # debug.h, global_types.h
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/media/cbm/
    ${CMAKE_SOURCE_DIR}/components_pc/
)

add_test(NAME blankimage_tests COMMAND blankimage_tests)

# ------------------------------------------------------------------------------
# file_size_t in include/global_types.h: what it converts to, and to().
# ------------------------------------------------------------------------------
add_executable(file_size_tests FileSizeTests.cpp)
target_include_directories(file_size_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
add_test(NAME file_size_tests COMMAND file_size_tests)

# ------------------------------------------------------------------------------
# The board Atari2600ROM names for a plain 2600 image, read off its code as MAME does.
# ------------------------------------------------------------------------------
add_executable(atari2600_mapper_tests
    Atari2600MapperTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/Atari2600Mapper.cpp
)
target_include_directories(atari2600_mapper_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/media/rom/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
add_test(NAME atari2600_mapper_tests COMMAND atari2600_mapper_tests)

# ------------------------------------------------------------------------------
# FileSystemSDFAT listings over a local directory, as on FujiNet-PC. See
# imddisk_tests above for UNIT_TESTS/FNIO_IS_STDIO.
# ------------------------------------------------------------------------------
add_executable(fssd_listing_tests
    FsSDListingTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSD.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(fssd_listing_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_compile_definitions(fssd_listing_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)

target_include_directories(fssd_listing_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/      # debug.h, global_types.h
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/
)

add_test(NAME fssd_listing_tests COMMAND fssd_listing_tests)

# ------------------------------------------------------------------------------
# DirCache sorting (lib/FileSystem/fnDirCache.cpp). Same utils sources as
# url_parser_utils: utils.cpp needs them to link.
# ------------------------------------------------------------------------------
add_executable(dircache_tests
    DirCacheTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(dircache_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
    )
endif()

target_include_directories(dircache_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
    ${MBEDTLS_INCLUDE_DIR}
)

target_link_libraries(dircache_tests PRIVATE ${MBEDCRYPTO_STATIC_LIB})
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    target_include_directories(dircache_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h
    )
    target_link_libraries(dircache_tests PRIVATE bcrypt)
endif()

add_test(NAME dircache_tests COMMAND dircache_tests)

# ------------------------------------------------------------------------------
# pdfPrinter page breaks for buffers that hold more than one line. Not on APPLE:
# there pdf_new_line() does not feed a line, the printer does it on LF.
# ------------------------------------------------------------------------------
if(NOT FUJINET_TARGET STREQUAL "APPLE")
  add_executable(pdf_printer_tests
      PDFPrinterTests.cpp
      ${CMAKE_SOURCE_DIR}/lib/printer-emulator/pdf_printer.cpp
      ${CMAKE_SOURCE_DIR}/lib/printer-emulator/printer_emulator.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSPIFFS.cpp
  )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(pdf_printer_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
    )
  endif()

  target_compile_definitions(pdf_printer_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)

  target_include_directories(pdf_printer_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/include/      # debug.h, global_types.h, atascii.h
      ${CMAKE_SOURCE_DIR}/lib/printer-emulator/
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/
      ${CMAKE_SOURCE_DIR}/lib/compat/
      ${CMAKE_SOURCE_DIR}/lib/utils/
      ${CMAKE_SOURCE_DIR}/components_pc/
  )

  add_test(NAME pdf_printer_tests COMMAND pdf_printer_tests)
endif()

# ------------------------------------------------------------------------------
# Heathkit H-25 printer emulator. RS232 only: that bus drops LF before the emulator.
# ------------------------------------------------------------------------------
if(FUJINET_TARGET STREQUAL "RS232")
  add_executable(h25_printer_tests
      H25PrinterTests.cpp
      ${CMAKE_SOURCE_DIR}/lib/printer-emulator/heathkit_h25.cpp
      ${CMAKE_SOURCE_DIR}/lib/printer-emulator/pdf_printer.cpp
      ${CMAKE_SOURCE_DIR}/lib/printer-emulator/printer_emulator.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSPIFFS.cpp
  )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(h25_printer_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
    )
  endif()

  target_compile_definitions(h25_printer_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)

  target_include_directories(h25_printer_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/include/
      ${CMAKE_SOURCE_DIR}/lib/printer-emulator/
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/
      ${CMAKE_SOURCE_DIR}/lib/compat/
      ${CMAKE_SOURCE_DIR}/lib/utils/
      ${CMAKE_SOURCE_DIR}/components_pc/
  )

  add_test(NAME h25_printer_tests COMMAND h25_printer_tests)
endif()

# ------------------------------------------------------------------------------
# Epson 80 printer emulator, and the XMM801 built on it. Without the platform
# macro the emulators need only PRINTER_UNSUPPORTED from the bus printer.h.
# ------------------------------------------------------------------------------
add_executable(epson_printer_tests
    EpsonPrinterTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/epson_80.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/atari_xmm801.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/pdf_printer.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/printer_emulator.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSPIFFS.cpp
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(epson_printer_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_compile_definitions(epson_printer_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)
target_compile_options(epson_printer_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})

target_include_directories(epson_printer_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/printer_stubs/     # printer.h
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/
)

add_test(NAME epson_printer_tests COMMAND epson_printer_tests)

# ------------------------------------------------------------------------------
# Policy check: no platform-specific BUILD_* ifdefs in the shared device bases.
# Customization there must go through a subclass override, never a #ifdef.
# This is a script, not a compiled test, so it's wired in directly via
# add_test rather than as a doctest executable.
# ------------------------------------------------------------------------------
find_package(Python3 COMPONENTS Interpreter REQUIRED)

add_test(
    NAME no_build_ifdefs_in_fujidevice
    COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/check_no_build_ifdefs.py
            ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice
            ${CMAKE_SOURCE_DIR}/lib/device/fujiClock
            ${CMAKE_SOURCE_DIR}/lib/device/NDevice
            ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive
)

# ------------------------------------------------------------------------------
# Policy check: media implementations must not access SYSTEM_BUS directly.
# The media layer should provide operations on the media itself (open, read,
# write, close, size, etc.) without knowing how those operations are requested.
# Bus/protocol handling belongs to the code handling the bus request.
# ------------------------------------------------------------------------------
add_test(
    NAME no_system_bus_in_media
    COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/check_no_system_bus.py
            ${CMAKE_SOURCE_DIR}/lib/media
)

# ------------------------------------------------------------------------------
# Policy check: no two headers the firmware can include have names that differ
# only in case. A disk that ignores case, as on macOS, can find the wrong one.
# ------------------------------------------------------------------------------
add_test(
    NAME no_header_case_clashes
    COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/check_header_case.py
            ${CMAKE_SOURCE_DIR}
)

if(FUJINET_TARGET STREQUAL "ATARI")
  # sioNetwork and NDevice with stubs for what they pull in, other than the URL
  # and path helpers, shared by the DSTATS test, the sioNetwork command tests and
  # the NDevice tests.
  add_library(sio_network_stubs OBJECT
    sioNetworkStubs.cpp
    channelStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/ImageParser.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/NDevice.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/NResponseBuffer.cpp
    ${CMAKE_SOURCE_DIR}/lib/task/BackgroundJob.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/sio/sioNetwork.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
    )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(sio_network_stubs PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
    )
  endif()
  find_package(Threads REQUIRED) # BackgroundJob
  target_link_libraries(sio_network_stubs PUBLIC ${MBEDCRYPTO_STATIC_LIB} image_lib Threads::Threads)
  if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    target_include_directories(sio_network_stubs PRIVATE
      ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h
    )
    target_link_libraries(sio_network_stubs PUBLIC bcrypt)
  endif()
  target_include_directories(sio_network_stubs PUBLIC
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/bus/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/device/
    ${CMAKE_SOURCE_DIR}/lib/config/
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/encoding/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/modem-sniffer/
    ${CMAKE_SOURCE_DIR}/lib/telnet/
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/
    ${CMAKE_SOURCE_DIR}/lib/task/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/hardware/
    ${CMAKE_SOURCE_DIR}/lib/tcpip/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/ftp/
    ${CMAKE_SOURCE_DIR}/lib/webdav/
    ${CMAKE_SOURCE_DIR}/lib/http/
    ${CMAKE_SOURCE_DIR}/lib/TNFSlib/
    ${CMAKE_SOURCE_DIR}/lib/fnjson/
    ${CMAKE_SOURCE_DIR}/lib/fnhtml/
    ${CMAKE_SOURCE_DIR}/lib/fntext/
    ${CMAKE_SOURCE_DIR}/lib/fnxml/
    ${CMAKE_SOURCE_DIR}/components_pc/
    ${CMAKE_SOURCE_DIR}/components_pc/libssh/include/
    ${CMAKE_BINARY_DIR}/components_pc/libssh/include/
    ${CMAKE_SOURCE_DIR}/components_pc/cJSON/
    ${CMAKE_SOURCE_DIR}/components_pc/mongoose/
    ${CMAKE_SOURCE_DIR}/components/gumbo-query/
    ${MBEDTLS_INCLUDE_DIR}
    )

  add_executable(sio_dstats_tests sioNetwork-DSTATS-test.cpp)
  target_link_libraries(sio_dstats_tests PRIVATE sio_network_stubs)
  add_test(NAME sio_dstats_tests COMMAND sio_dstats_tests)

  # What sioNetwork sends back for a command, through the bus stubs.
  add_executable(sio_network_tests sioNetworkTests.cpp)
  target_link_libraries(sio_network_tests PRIVATE sio_network_stubs)
  add_test(NAME sio_network_tests COMMAND sio_network_tests)

  # What a test of sioDisk links, apart from its clock.
  set(SIO_DISK_SOURCES
    sioDiskStubs.cpp
    hostStubs.cpp
    channelStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/sio/disk.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/sio/cassette.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/sio/cassetteTrail.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/ATRMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/XEXMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/ATXMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/TrackTranslator.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/PercomBlock.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/sio/FujiSIOPacket.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/DaisyChain.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSPIFFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSD.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFileLocal.cpp
    ${CMAKE_SOURCE_DIR}/lib/hardware/IOChannel.cpp
  )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND SIO_DISK_SOURCES
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
    )
  endif()

  # Disk images through the real sioDisk: mount, then the commands the bus hands
  # it, on in-memory images.
  add_executable(sio_disk_tests
    SIODiskTests.cpp
    SIODiskCommandTests.cpp
    SIODiskErrorTests.cpp
    SIOCassetteTests.cpp
    sioClockStubs.cpp
    ${SIO_DISK_SOURCES}
  )
  target_compile_definitions(sio_disk_tests PRIVATE UNIT_TESTS FLASH_SPIFFS)
  target_include_directories(sio_disk_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/bus/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/device/
    ${CMAKE_SOURCE_DIR}/lib/config/
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/encoding/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/modem-sniffer/
    ${CMAKE_SOURCE_DIR}/lib/telnet/
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/
    ${CMAKE_SOURCE_DIR}/lib/task/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/afp/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/hardware/
    ${CMAKE_SOURCE_DIR}/lib/tcpip/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/ftp/
    ${CMAKE_SOURCE_DIR}/lib/webdav/
    ${CMAKE_SOURCE_DIR}/lib/http/
    ${CMAKE_SOURCE_DIR}/lib/TNFSlib/
    ${CMAKE_SOURCE_DIR}/lib/fnjson/
    ${CMAKE_SOURCE_DIR}/lib/fnhtml/
    ${CMAKE_SOURCE_DIR}/lib/fntext/
    ${CMAKE_SOURCE_DIR}/lib/fnxml/
    ${CMAKE_SOURCE_DIR}/components_pc/
    ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h on Windows
    ${CMAKE_SOURCE_DIR}/components_pc/libssh/include/
    ${CMAKE_BINARY_DIR}/components_pc/libssh/include/
    ${CMAKE_SOURCE_DIR}/components_pc/cJSON/
    ${CMAKE_SOURCE_DIR}/components_pc/mongoose/
    ${CMAKE_SOURCE_DIR}/components/gumbo-query/
    ${MBEDTLS_INCLUDE_DIR}
    )
  if(WIN32)
    target_link_libraries(sio_disk_tests PRIVATE ws2_32)
  endif()
  add_test(NAME sio_disk_tests COMMAND sio_disk_tests)

  # The ATX drive emulation through sioDisk, on a clock the tests turn by hand.
  add_executable(atx_drive_tests ATXDriveTests.cpp ${SIO_DISK_SOURCES})
  target_compile_definitions(atx_drive_tests PRIVATE UNIT_TESTS FLASH_SPIFFS)
  get_target_property(SIO_DISK_INCLUDES sio_disk_tests INCLUDE_DIRECTORIES)
  target_include_directories(atx_drive_tests PRIVATE ${SIO_DISK_INCLUDES})
  if(WIN32)
    target_link_libraries(atx_drive_tests PRIVATE ws2_32)
  endif()
  add_test(NAME atx_drive_tests COMMAND atx_drive_tests)

  # The shared NDevice on its own; ATARI-only only because the stubs are.
  add_executable(ndevice_tests NDeviceTests.cpp NResponseBufferTests.cpp ImageParserTests.cpp)
  target_compile_definitions(ndevice_tests PRIVATE IMAGE_CORPUS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/image_corpus")
  target_link_libraries(ndevice_tests PRIVATE sio_network_stubs)
  add_test(NAME ndevice_tests COMMAND ndevice_tests)

  # ----------------------------------------------------------------------------
  # The query output mode, end to end through a real parser: NET_SET_PARAMETER
  # flags, NET_QUERY, and the bytes that come back. XMLParser stands in for all
  # three modes - the flag plumbing and the ASCII fold are shared - and it is the
  # one whose library (tinyxml2) links without Gumbo or cJSON behind it.
  #
  # ATARI-only for the same reason as sio_dstats_tests: the bus headers need a
  # concrete systemBus.
  #
  # NParserReadTests.cpp shares its stubs: NParser::read() when the protocol
  # leaves fewer bytes than asked for (#1689). NQueryChainTests.cpp: an XML
  # parser over another's query value.
  # ----------------------------------------------------------------------------
  add_executable(nquery_output_mode_tests
    NQueryOutputModeTests.cpp
    NParserReadTests.cpp
    NQueryChainTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/NParser.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/XMLParser.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/NResponseBuffer.cpp
    ${CMAKE_SOURCE_DIR}/lib/fntext/fn_sanitize.cpp
    ${CMAKE_SOURCE_DIR}/lib/fnxml/fnxml.cpp
    ${CMAKE_SOURCE_DIR}/lib/fnxml/fnxml_query.cpp
    ${CMAKE_SOURCE_DIR}/lib/tinyxml2/tinyxml2.cpp
    )
  target_include_directories(nquery_output_mode_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/bus/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/device/
    ${CMAKE_SOURCE_DIR}/lib/config/
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/encoding/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/modem-sniffer/
    ${CMAKE_SOURCE_DIR}/lib/telnet/
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/
    ${CMAKE_SOURCE_DIR}/lib/task/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/hardware/
    ${CMAKE_SOURCE_DIR}/lib/tcpip/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/ftp/
    ${CMAKE_SOURCE_DIR}/lib/webdav/
    ${CMAKE_SOURCE_DIR}/lib/http/
    ${CMAKE_SOURCE_DIR}/lib/TNFSlib/
    ${CMAKE_SOURCE_DIR}/lib/fnjson/
    ${CMAKE_SOURCE_DIR}/lib/fnhtml/
    ${CMAKE_SOURCE_DIR}/lib/fntext/
    ${CMAKE_SOURCE_DIR}/lib/fnxml/
    ${CMAKE_SOURCE_DIR}/components_pc/
    ${CMAKE_SOURCE_DIR}/components_pc/libssh/include/
    ${CMAKE_BINARY_DIR}/components_pc/libssh/include/
    ${CMAKE_SOURCE_DIR}/components_pc/cJSON/
    ${CMAKE_SOURCE_DIR}/components_pc/mongoose/
    ${CMAKE_SOURCE_DIR}/components/gumbo-query/
    ${MBEDTLS_INCLUDE_DIR}
    ${CMAKE_SOURCE_DIR}/lib/tinyxml2/
    )
  target_link_libraries(nquery_output_mode_tests PRIVATE)
  add_test(NAME nquery_output_mode_tests COMMAND nquery_output_mode_tests)
endif()

if(FUJINET_TARGET STREQUAL "ADAM")
  add_executable(adamnet_phase_tests
    AdamNetPhaseTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/adamnet/AdamNetPhase.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/adamnet/FujiAdamPacket.cpp
  )
  target_compile_definitions(adamnet_phase_tests PRIVATE UNIT_TESTS)
  target_compile_options(adamnet_phase_tests PRIVATE -UNDEBUG)
  target_include_directories(adamnet_phase_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/bus/
    ${CMAKE_SOURCE_DIR}/lib/bus/adamnet/
    ${CMAKE_SOURCE_DIR}/components_pc/
  )
  if(WIN32)
    target_link_libraries(adamnet_phase_tests PRIVATE ws2_32)
  endif()
  add_test(NAME adamnet_phase_tests COMMAND adamnet_phase_tests)

  add_executable(adam_network_receive_tests
    AdamNetworkReceiveTests.cpp
    adamNetworkReceiveStubs.cpp
    channelStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/ImageParser.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/NDevice.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/NResponseBuffer.cpp
    ${CMAKE_SOURCE_DIR}/lib/task/BackgroundJob.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/adamnet/adamNetwork.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/adamnet/FujiAdamPacket.cpp
  )
  find_package(Threads REQUIRED)
  target_link_libraries(adam_network_receive_tests PRIVATE image_lib Threads::Threads)
  target_include_directories(adam_network_receive_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/bus/
    ${CMAKE_SOURCE_DIR}/lib/bus/adamnet/
    ${CMAKE_SOURCE_DIR}/lib/device/
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/
    ${CMAKE_SOURCE_DIR}/lib/task/
    ${CMAKE_SOURCE_DIR}/lib/device/adamnet/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/hardware/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/
    ${CMAKE_SOURCE_DIR}/lib/encoding/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/modem-sniffer/
    ${CMAKE_SOURCE_DIR}/lib/telnet/
    ${CMAKE_SOURCE_DIR}/lib/tcpip/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/ftp/
    ${CMAKE_SOURCE_DIR}/lib/webdav/
    ${CMAKE_SOURCE_DIR}/lib/http/
    ${CMAKE_SOURCE_DIR}/lib/TNFSlib/
    ${CMAKE_SOURCE_DIR}/components_pc/libssh/include/
    ${CMAKE_BINARY_DIR}/components_pc/libssh/include/
    ${CMAKE_SOURCE_DIR}/components_pc/mongoose/
    ${CMAKE_SOURCE_DIR}/components/gumbo-query/
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/
    ${CMAKE_SOURCE_DIR}/components_pc/doctest/
    ${CMAKE_SOURCE_DIR}/components_pc/cJSON/
    ${CMAKE_SOURCE_DIR}/lib/fnjson/
    ${CMAKE_SOURCE_DIR}/lib/fnhtml/
    ${CMAKE_SOURCE_DIR}/lib/fnxml/
    ${CMAKE_SOURCE_DIR}/lib/fntext/
    ${CMAKE_SOURCE_DIR}/lib/tinyxml2/
    ${CMAKE_SOURCE_DIR}/lib/config/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${MBEDTLS_INCLUDE_DIR}
  )
  if(WIN32)
    target_link_libraries(adam_network_receive_tests PRIVATE ws2_32)
  endif()
  add_test(NAME adam_network_receive_tests COMMAND adam_network_receive_tests)

  # Disk images through the real adamDisk: mount, then the block number and
  # block data the bus hands it, for DDP and DSK, on in-memory images.
  add_executable(adam_disk_tests
    AdamDiskTests.cpp
    adamDiskStubs.cpp
    channelStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/adamnet/disk.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/adamnet/FujiAdamPacket.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/AdamDDP.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/AdamDSK.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/DaisyChain.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSPIFFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFileLocal.cpp
  )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(adam_disk_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
    )
  endif()
  target_compile_definitions(adam_disk_tests PRIVATE UNIT_TESTS FLASH_SPIFFS)
  target_include_directories(adam_disk_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/bus/
    ${CMAKE_SOURCE_DIR}/lib/bus/adamnet/
    ${CMAKE_SOURCE_DIR}/lib/device/
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/
    ${CMAKE_SOURCE_DIR}/lib/task/
    ${CMAKE_SOURCE_DIR}/lib/device/adamnet/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/hardware/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/
    ${CMAKE_SOURCE_DIR}/lib/encoding/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/modem-sniffer/
    ${CMAKE_SOURCE_DIR}/lib/telnet/
    ${CMAKE_SOURCE_DIR}/lib/tcpip/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/ftp/
    ${CMAKE_SOURCE_DIR}/lib/webdav/
    ${CMAKE_SOURCE_DIR}/lib/http/
    ${CMAKE_SOURCE_DIR}/lib/TNFSlib/
    ${CMAKE_SOURCE_DIR}/components_pc/libssh/include/
    ${CMAKE_BINARY_DIR}/components_pc/libssh/include/
    ${CMAKE_SOURCE_DIR}/components_pc/mongoose/
    ${CMAKE_SOURCE_DIR}/components/gumbo-query/
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/
    ${CMAKE_SOURCE_DIR}/components_pc/doctest/
    ${CMAKE_SOURCE_DIR}/components_pc/cJSON/
    ${CMAKE_SOURCE_DIR}/lib/fnjson/
    ${CMAKE_SOURCE_DIR}/lib/fnhtml/
    ${CMAKE_SOURCE_DIR}/lib/fnxml/
    ${CMAKE_SOURCE_DIR}/lib/fntext/
    ${CMAKE_SOURCE_DIR}/lib/tinyxml2/
    ${CMAKE_SOURCE_DIR}/lib/config/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${MBEDTLS_INCLUDE_DIR}
  )
  if(WIN32)
    target_link_libraries(adam_disk_tests PRIVATE ws2_32)
  endif()
  add_test(NAME adam_disk_tests COMMAND adam_disk_tests)
endif()

# ------------------------------------------------------------------------------
# ROM mounts through the real drivewireDisk and rs232Disk: what reaches the
# cartridge's RP2040 at FUJI_DEVICEID::DBC and what mount() returns.
# romMountStubs.cpp, built against each target's systemBus, records the
# FujiBus packets and scripts the replies, and serves fujiHost files from
# memory. UNIT_TESTS as for imddisk_tests above; fnFile stays the
# FileHandler both builds use, so the tests can count closes on their handles.
# ------------------------------------------------------------------------------
set(ROM_MOUNT_TEST_INCLUDES
  ${CMAKE_SOURCE_DIR}/include/
  ${CMAKE_SOURCE_DIR}/lib/
  ${CMAKE_SOURCE_DIR}/lib/bus/
  ${CMAKE_SOURCE_DIR}/lib/device/
  ${CMAKE_SOURCE_DIR}/lib/device/NDevice/
  ${CMAKE_SOURCE_DIR}/lib/task/
  ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
  ${CMAKE_SOURCE_DIR}/lib/afp/
  ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
  ${CMAKE_SOURCE_DIR}/lib/hardware/
  ${CMAKE_SOURCE_DIR}/lib/sam/
  ${CMAKE_SOURCE_DIR}/lib/printer-emulator/
  ${CMAKE_SOURCE_DIR}/lib/encoding/
  ${CMAKE_SOURCE_DIR}/lib/media/
  ${CMAKE_SOURCE_DIR}/lib/fuji/
  ${CMAKE_SOURCE_DIR}/lib/modem-sniffer/
  ${CMAKE_SOURCE_DIR}/lib/telnet/
  ${CMAKE_SOURCE_DIR}/lib/tcpip/
  ${CMAKE_SOURCE_DIR}/lib/compat/
  ${CMAKE_SOURCE_DIR}/lib/ftp/
  ${CMAKE_SOURCE_DIR}/lib/webdav/
  ${CMAKE_SOURCE_DIR}/lib/http/
  ${CMAKE_SOURCE_DIR}/lib/TNFSlib/
  ${CMAKE_SOURCE_DIR}/components_pc/libssh/include/
  ${CMAKE_BINARY_DIR}/components_pc/libssh/include/
  ${CMAKE_SOURCE_DIR}/components_pc/mongoose/
  ${CMAKE_SOURCE_DIR}/components/gumbo-query/
  ${CMAKE_SOURCE_DIR}/lib/network-protocol/
  ${CMAKE_SOURCE_DIR}/lib/utils/
  ${CMAKE_SOURCE_DIR}/components_pc/
  ${CMAKE_SOURCE_DIR}/components_pc/cJSON/
  ${CMAKE_SOURCE_DIR}/lib/fnjson/
  ${CMAKE_SOURCE_DIR}/lib/fnhtml/
  ${CMAKE_SOURCE_DIR}/lib/fnxml/
  ${CMAKE_SOURCE_DIR}/lib/fntext/
  ${CMAKE_SOURCE_DIR}/lib/tinyxml2/
  ${CMAKE_SOURCE_DIR}/lib/config/
  ${CMAKE_SOURCE_DIR}/lib/FileSystem/
  ${MBEDTLS_INCLUDE_DIR}
)

if(FUJINET_TARGET STREQUAL "COCO")
  add_executable(drivewire_rom_mount_tests
    DrivewireROMMountTests.cpp
    romMountStubs.cpp
    hostStubs.cpp
    drivewireBusStubs.cpp
    channelStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/drivewire/disk.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/Cartridge/Cartridge.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/ROMMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/CoCoCartROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/PMD85ROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/CoCoDSK.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/CoCoDMK.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DragonVDK.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/CoCoCAS.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/casIndex.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/casReader.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/decbLayout.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/FujiBusPacket.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/DaisyChain.cpp
  )
  target_compile_definitions(drivewire_rom_mount_tests PRIVATE
    UNIT_TESTS)
  target_include_directories(drivewire_rom_mount_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/device/drivewire/
    ${CMAKE_SOURCE_DIR}/lib/bus/drivewire/
    ${CMAKE_SOURCE_DIR}/lib/device/Cartridge/
    ${ROM_MOUNT_TEST_INCLUDES}
  )
  if(WIN32)
    target_link_libraries(drivewire_rom_mount_tests PRIVATE ws2_32)
  endif()
  add_test(NAME drivewire_rom_mount_tests COMMAND drivewire_rom_mount_tests)

  # Disk images through the real drivewireDisk: mount, read, write, and unmount
  # for each format, on in-memory images.
  add_executable(drivewire_disk_tests
    DrivewireDiskTests.cpp
    romMountStubs.cpp
    hostStubs.cpp
    drivewireBusStubs.cpp
    channelStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/drivewire/disk.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/CoCoDSK.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/CoCoDMK.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DragonVDK.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/CoCoCAS.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/casIndex.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/casReader.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/decbLayout.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/FujiBusPacket.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/DaisyChain.cpp
  )
  target_compile_definitions(drivewire_disk_tests PRIVATE UNIT_TESTS)
  target_include_directories(drivewire_disk_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/device/drivewire/
    ${CMAKE_SOURCE_DIR}/lib/bus/drivewire/
    ${ROM_MOUNT_TEST_INCLUDES}
  )
  if(WIN32)
    target_link_libraries(drivewire_disk_tests PRIVATE ws2_32)
  endif()
  add_test(NAME drivewire_disk_tests COMMAND drivewire_disk_tests)
endif()

if(FUJINET_TARGET STREQUAL "RS232")
  add_executable(rs232_rom_mount_tests
    RS232ROMMountTests.cpp
    romMountStubs.cpp
    hostStubs.cpp
    channelStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/rs232/disk.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/PercomBlock.cpp
    msxDiskStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/MSXDiskImage.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSPIFFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFileLocal.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/Cartridge/Cartridge.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/IMDImage.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/RawDisk.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/IMDDisk.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/JV1Disk.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/AltairDSK.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/ROMMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/LegacyROMMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/Atari2600ROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/Atari2600Mapper.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/Atari5200ROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/Atari7800ROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/ChannelFROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/ColecoROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/IntellicartROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/IntellivisionROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/MSXROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/MSXROMDatabase.cpp
    ${CMAKE_SOURCE_DIR}/lib/encoding/hash.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/NESROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/SegaMasterROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/StudioIIROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/rom/ZXSpectrumROM.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/FujiBusPacket.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/DaisyChain.cpp
  )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(rs232_rom_mount_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
    )
  endif()
  target_compile_definitions(rs232_rom_mount_tests PRIVATE UNIT_TESTS FLASH_SPIFFS)
  target_include_directories(rs232_rom_mount_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/device/rs232/
    ${CMAKE_SOURCE_DIR}/lib/bus/rs232/
    ${CMAKE_SOURCE_DIR}/lib/media/rs232/
    ${CMAKE_SOURCE_DIR}/lib/device/Cartridge/
    ${ROM_MOUNT_TEST_INCLUDES}
  )
  target_include_directories(rs232_rom_mount_tests PRIVATE ${MBEDTLS_INCLUDE_DIR})
  target_link_libraries(rs232_rom_mount_tests PRIVATE ${MBEDCRYPTO_STATIC_LIB})
  if(WIN32)
    target_include_directories(rs232_rom_mount_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h
    )
    target_link_libraries(rs232_rom_mount_tests PRIVATE ws2_32 bcrypt)
  endif()
  add_test(NAME rs232_rom_mount_tests COMMAND rs232_rom_mount_tests)

  # Disk images through the real rs232Disk: mount, then READ, PUT, WRITE, and
  # STATUS packets for each format, on in-memory images.
  add_executable(rs232_disk_tests
    RS232DiskTests.cpp
    romMountStubs.cpp
    hostStubs.cpp
    channelStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/rs232/disk.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/PercomBlock.cpp
    msxDiskStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/MSXDiskImage.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSPIFFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFileLocal.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/IMDImage.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/RawDisk.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/IMDDisk.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/JV1Disk.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/AltairDSK.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/FujiBusPacket.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/DaisyChain.cpp
  )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(rs232_disk_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
    )
  endif()
  target_compile_definitions(rs232_disk_tests PRIVATE UNIT_TESTS FLASH_SPIFFS)
  target_include_directories(rs232_disk_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/device/rs232/
    ${CMAKE_SOURCE_DIR}/lib/bus/rs232/
    ${CMAKE_SOURCE_DIR}/lib/media/disk/
    ${ROM_MOUNT_TEST_INCLUDES}
  )
  if(WIN32)
    target_link_libraries(rs232_disk_tests PRIVATE ws2_32)
  endif()
  add_test(NAME rs232_disk_tests COMMAND rs232_disk_tests)

  # WRITE packets through the real rs232Printer. It creates each of its
  # emulators by name, so all of them link here.
  add_executable(rs232_printer_tests
    RS232PrinterTests.cpp
    romMountStubs.cpp
    channelStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/rs232/printer.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/printer_emulator.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/file_printer.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/html_printer.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/pdf_printer.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/png_printer.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/svg_plotter.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/atari_820.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/atari_822.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/atari_825.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/atari_1020.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/atari_1025.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/atari_1027.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/atari_1029.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/atari_xmm801.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/atari_xdm121.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/epson_80.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/okimate_10.cpp
    ${CMAKE_SOURCE_DIR}/lib/printer-emulator/heathkit_h25.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSPIFFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSD.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFileLocal.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/DaisyChain.cpp
  )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(rs232_printer_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
    )
  endif()
  target_compile_definitions(rs232_printer_tests PRIVATE UNIT_TESTS FLASH_SPIFFS)
  target_include_directories(rs232_printer_tests PRIVATE ${ROM_MOUNT_TEST_INCLUDES})
  if(WIN32)
    target_link_libraries(rs232_printer_tests PRIVATE ws2_32)
  endif()
  add_test(NAME rs232_printer_tests COMMAND rs232_printer_tests)
endif()

# ------------------------------------------------------------------------------
# Disk images through the real iwmDisk: mount, then the SmartPort READ BLOCK and
# WRITE BLOCK the bus hands it, for PO, DO, DSK, and 2MG, on in-memory images.
# ------------------------------------------------------------------------------
if(FUJINET_TARGET STREQUAL "APPLE")
  add_executable(iwm_disk_tests
    IWMDiskTests.cpp
    iwmDiskStubs.cpp
    channelStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/iwm/disk.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/Apple2MG.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/DaisyChain.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSPIFFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFileLocal.cpp
  )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(iwm_disk_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
    )
  endif()
  target_compile_definitions(iwm_disk_tests PRIVATE UNIT_TESTS FLASH_SPIFFS)
  target_include_directories(iwm_disk_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/device/iwm/
    ${CMAKE_SOURCE_DIR}/lib/bus/iwm/
    ${CMAKE_SOURCE_DIR}/lib/devrelay/service/
    ${CMAKE_SOURCE_DIR}/lib/devrelay/types/
    ${ROM_MOUNT_TEST_INCLUDES}
  )
  if(WIN32)
    target_link_libraries(iwm_disk_tests PRIVATE ws2_32)
  endif()
  add_test(NAME iwm_disk_tests COMMAND iwm_disk_tests)
endif()

# ------------------------------------------------------------------------------
# Disk images through the real iecDrive: mount, then the OPEN, READ, WRITE, and
# CLOSE the bus hands it on a channel, on in-memory D64 images read through
# Meatloaf.
#
# IECNetworkTests.cpp shares its bus: the reply to a network write.
#
# HTTPMStreamTests.cpp adds Meatloaf's HTTP file system, over a stand-in for
# ESP-IDF's HTTP client.
# ------------------------------------------------------------------------------
if(FUJINET_TARGET STREQUAL "IEC")
  add_executable(iec_disk_tests
    IECDiskTests.cpp
    IECMemoryReadTests.cpp
    iecDiskStubs.cpp
    IECNetworkTests.cpp
    IECMemoryWriteTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/iec/iecNetwork.cpp
    channelStubs.cpp
    IECSaveTests.cpp
    HTTPMStreamTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/meatloaf/network/http.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/iec/drive.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/iec/IECFileDevice.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/iec/IECDevice.cpp
    ${CMAKE_SOURCE_DIR}/lib/meatloaf/meatloaf.cpp
    ${CMAKE_SOURCE_DIR}/lib/meatloaf/meat_media.cpp
    ${CMAKE_SOURCE_DIR}/lib/meatloaf/device/flash.cpp
    ${CMAKE_SOURCE_DIR}/lib/meatloaf/device/fnfile.cpp
    ${CMAKE_SOURCE_DIR}/lib/meatloaf/disk/d64.cpp
    ${CMAKE_SOURCE_DIR}/lib/meatloaf/file/p00.cpp
    ${CMAKE_SOURCE_DIR}/lib/meatloaf/tape/t64.cpp
    ${CMAKE_SOURCE_DIR}/lib/meatloaf/tape/tcrt.cpp
    ${CMAKE_SOURCE_DIR}/lib/meatloaf/wrappers/iec_buffer.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/cbm/mediaType.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/cbm/BlankImage.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFileLocal.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSD.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/iec/iec.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/iec/IECBusHandler.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/iec/NetIEC.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/iec/virtualDevice.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/iec/FujiIECPacket.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/DaisyChain.cpp
    ${CMAKE_SOURCE_DIR}/lib/hardware/IOChannel.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
  )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(iec_disk_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
    )
  endif()
  target_compile_definitions(iec_disk_tests PRIVATE UNIT_TESTS)
  target_include_directories(iec_disk_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/http_client_stubs/
    ${CMAKE_SOURCE_DIR}/lib/device/iec/
    ${CMAKE_SOURCE_DIR}/lib/bus/iec/
    ${CMAKE_SOURCE_DIR}/lib/meatloaf/
    ${CMAKE_SOURCE_DIR}/lib/display/
    ${CMAKE_SOURCE_DIR}/lib/device/NDevice/
    ${CMAKE_SOURCE_DIR}/lib/task/
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/media/cbm/
    ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h on Windows
    ${ROM_MOUNT_TEST_INCLUDES}
  )
  target_link_libraries(iec_disk_tests PRIVATE ${MBEDCRYPTO_STATIC_LIB})
  if(WIN32)
    target_link_libraries(iec_disk_tests PRIVATE ws2_32)
  endif()
  add_test(NAME iec_disk_tests COMMAND iec_disk_tests)

  # The bus handler on simulated lines, which IECBusLines.h puts in place of IEChost.h
  add_executable(iec_bus_lines_tests
    IECBusLinesTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/iec/IECBusHandler.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/iec/IECDevice.cpp
  )
  target_compile_options(iec_bus_lines_tests PRIVATE
    "SHELL:-include ${CMAKE_SOURCE_DIR}/tests/IECBusLines.h"
  )
  target_include_directories(iec_bus_lines_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components_pc/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/bus/
    ${CMAKE_SOURCE_DIR}/lib/bus/iec/
  )
  add_test(NAME iec_bus_lines_tests COMMAND iec_bus_lines_tests)
endif()

# ------------------------------------------------------------------------------
# Request header serialization in the vendored HTTP client. A single header is
# never split across buffers, and getting that boundary wrong drops the blank
# line that ends the header block - the server then reads the body as headers
# (issue #1554, OneDrive's 2 KB bearer token vs the 512-byte default buffer).
# fn_http_header.cpp needs only esp_log.h/esp_err.h, stubbed here, so the
# boundary is cheap to pin down without hardware.
#
# lib/fn_esp_http_client/ is ESP-only and is not part of the fujinet-pc build;
# this target is the only thing that compiles it on a host. It needs BSD
# sys/queue.h, which mingw-w64 does not ship, so skip the test where that header
# is missing rather than vendor a copy - the code under test never runs there,
# and the Linux and macOS jobs still gate it.
# ------------------------------------------------------------------------------
include(CheckIncludeFileCXX)
check_include_file_cxx("sys/queue.h" HAVE_SYS_QUEUE_H)

if(HAVE_SYS_QUEUE_H)
  add_executable(http_header_tests
      HttpHeaderTests.cpp
      ${CMAKE_SOURCE_DIR}/lib/fn_esp_http_client/fn_http_header.cpp
      ${CMAKE_SOURCE_DIR}/lib/fn_esp_http_client/fn_http_utils.cpp
  )

  target_include_directories(http_header_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/tests/esp_stubs/           # esp_log.h, esp_err.h
      ${CMAKE_SOURCE_DIR}/lib/fn_esp_http_client/
      ${CMAKE_SOURCE_DIR}/components_pc/             # doctest
  )

  add_test(NAME http_header_tests COMMAND http_header_tests)
else()
  message(STATUS "sys/queue.h not available - skipping http_header_tests")
endif()

# The ESP-only WebDAV server's registered methods, against a stub http_parser.h.
add_executable(webdav_methods_tests
    WebDavMethodsTests.cpp
)

target_include_directories(webdav_methods_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/esp_stubs/           # http_parser.h
    ${CMAKE_SOURCE_DIR}/lib/http/webdav/
    ${CMAKE_SOURCE_DIR}/components_pc/             # doctest
)

add_test(NAME webdav_methods_tests COMMAND webdav_methods_tests)

add_executable(webdav_util_tests
    WebDavUtilTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/http/webdav/dav_locks.cpp
    ${CMAKE_SOURCE_DIR}/lib/http/webdav/dav_util.cpp
    ${CMAKE_SOURCE_DIR}/lib/http/webdav/dav_xml.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(webdav_util_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
    )
endif()

target_include_directories(webdav_util_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/http/webdav/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/components_pc/             # doctest
    ${MBEDTLS_INCLUDE_DIR}                         # expat.h on Windows
)

target_link_libraries(webdav_util_tests PRIVATE expat ${MBEDCRYPTO_STATIC_LIB})
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    target_include_directories(webdav_util_tests PRIVATE
        ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h
    )
    target_link_libraries(webdav_util_tests PRIVATE bcrypt)
endif()

add_test(NAME webdav_util_tests COMMAND webdav_util_tests)

# Files moving through the ESP-only WebDAV server (#1839), over the real
# lib/http/webdav and Meatloaf FlashMFile code. Meatloaf does not compile on
# a host, so webdav_transfer_test.py mirrors the needed sources into the
# build directory, trims meatloaf.cpp to the Flash filesystem, and compiles
# them with the stand-ins in tests/webdav/ and a fake esp_http_server.
if(UNIX)
  add_test(NAME webdav_transfer_tests COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/webdav_transfer_test.py
      --compiler ${CMAKE_CXX_COMPILER}
      --source ${CMAKE_SOURCE_DIR}
      --work ${CMAKE_CURRENT_BINARY_DIR}/webdav_transfer
      --mbedtls-include "${MBEDTLS_INCLUDE_DIR}"
      --mbedtls-lib "${MBEDTLS_LIBRARY_DIR}"
      --sysroot "${CMAKE_OSX_SYSROOT}")
  set_tests_properties(webdav_transfer_tests PROPERTIES TIMEOUT 300)
endif()

# What the LED strip shows, over a stand-in for Espressif's led_strip component.
add_executable(display_leds_tests
    DisplayLEDsTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/display/displayLEDs.cpp
)
target_compile_definitions(display_leds_tests PRIVATE UNIT_TESTS)
target_include_directories(display_leds_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/display_stubs/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/display/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
add_test(NAME display_leds_tests COMMAND display_leds_tests)

# The Apple II and Macintosh GCR encoding, checked against a separate decoder.
add_executable(apple_gcr_codec_tests
    AppleGCRCodecTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/AppleGCRCodec.cpp
)
target_include_directories(apple_gcr_codec_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
add_test(NAME apple_gcr_codec_tests COMMAND apple_gcr_codec_tests)

# ------------------------------------------------------------------------------
# afpfs-ng (AFP client).
# ------------------------------------------------------------------------------
# The two Randnum logins. The helper supplies proto_login.c's requests, so the
# linker leaves that file out.
add_executable(afp_randnum_login_tests
    AFPRandnumLoginTests.cpp
    AFPRandnumLoginHelper.c
)
target_include_directories(afp_randnum_login_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/esp32/
    ${MBEDTLS_INCLUDE_DIR}
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_randnum_login_tests PRIVATE afpfs_fn)
if(WIN32)
  # The helper reads the library's own headers, so it needs the same shims.
  set_source_files_properties(AFPRandnumLoginHelper.c PROPERTIES
      INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/include"
      COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.h"
  )
endif()
add_test(NAME afp_randnum_login_tests COMMAND afp_randnum_login_tests)

# afpfs-ng's gcrypt shim (MbedTLS bignum and MD5, CAST5, DES, random) against
# published vectors.
add_executable(afp_gcrypt_tests
    AfpGcryptTests.cpp
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/esp32/gcrypt.c
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/esp32/cast5.c
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/esp32/des.c
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/esp32/afp_random.c
)
target_include_directories(afp_gcrypt_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/esp32/
    ${MBEDTLS_INCLUDE_DIR}
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_gcrypt_tests PRIVATE ${MBEDCRYPTO_STATIC_LIB} pthread)
if(WIN32)
  target_link_libraries(afp_gcrypt_tests PRIVATE bcrypt)
endif()
add_test(NAME afp_gcrypt_tests COMMAND afp_gcrypt_tests)

# afpfs-ng MacRoman to and from UTF-8. macroman.c and utf8.c stand alone.
add_executable(afp_macroman_tests
    AfpMacRomanTests.cpp
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/macroman.c
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/utf8.c
)
target_include_directories(afp_macroman_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
add_test(NAME afp_macroman_tests COMMAND afp_macroman_tests)

# afpfs-ng file names on the way to and from the server, and in a listing.
add_executable(afp_name_tests
    AFPNameTests.cpp
    AFPNameHelper.c
    AFPTestClient.c
)
target_include_directories(afp_name_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_name_tests PRIVATE afpfs_fn)
if(WIN32)
  # The helpers read the library's own headers, so they need the same shims.
  set_source_files_properties(AFPNameHelper.c AFPTestClient.c PROPERTIES
      INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/include"
      COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.h"
  )
endif()
add_test(NAME afp_name_tests COMMAND afp_name_tests)
set_tests_properties(afp_name_tests PROPERTIES TIMEOUT 60)

# afpfs-ng linked as a whole on the host.
add_executable(afp_uam_tests AfpUamTests.cpp)
target_include_directories(afp_uam_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_uam_tests PRIVATE afpfs_fn)
add_test(NAME afp_uam_tests COMMAND afp_uam_tests)

# Why an afpfs-ng login failed, against a small server on loopback.
add_executable(afp_login_error_tests
    AFPLoginErrorTests.cpp
    AFPLoginErrorHelper.c
    AFPTestClient.c
)
target_include_directories(afp_login_error_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_login_error_tests PRIVATE afpfs_fn)
set_property(TARGET afp_login_error_tests PROPERTY C_STANDARD 17) # as afpfs_fn, whose afp.c the helper compiles
if(WIN32)
  # The helpers read the library's own headers, so they need the same shims.
  set_source_files_properties(AFPLoginErrorHelper.c AFPTestClient.c PROPERTIES
      INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/include"
      COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.h"
  )
  # utils.h, which afp.c includes, has its own min() and max()
  target_compile_definitions(afp_login_error_tests PRIVATE NOMINMAX)
endif()
add_test(NAME afp_login_error_tests COMMAND afp_login_error_tests)
set_tests_properties(afp_login_error_tests PROPERTIES TIMEOUT 60)

add_executable(afp_loop_tests AfpLoopTests.cpp)
target_include_directories(afp_loop_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_loop_tests PRIVATE afpfs_fn)
add_test(NAME afp_loop_tests COMMAND afp_loop_tests)

# afpfs-ng's event loop. It replaces pselect(), which would clash with the one
# afpfs-ng brings for Windows (win32/win32_compat.c).
if(NOT WIN32)
  add_executable(afp_event_loop_tests
      AFPEventLoopTests.cpp
      AFPEventLoopHelper.c
      AFPTestClient.c
  )
  target_include_directories(afp_event_loop_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/include/
      ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
      ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
  )
  target_link_libraries(afp_event_loop_tests PRIVATE afpfs_fn)
  add_test(NAME afp_event_loop_tests COMMAND afp_event_loop_tests)
  set_tests_properties(afp_event_loop_tests PROPERTIES TIMEOUT 60)
endif()

# Threads waiting for afpfs-ng's event loop to start.
add_executable(afp_loop_start_tests
    AFPLoopStartTests.cpp
    AFPTestClient.c
)
target_include_directories(afp_loop_start_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_loop_start_tests PRIVATE afpfs_fn)
if(WIN32)
  # The helper reads the library's own headers, so it needs the same shims.
  set_source_files_properties(AFPTestClient.c PROPERTIES
      INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/include"
      COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.h"
  )
endif()
add_test(NAME afp_loop_start_tests COMMAND afp_loop_start_tests)
set_tests_properties(afp_loop_start_tests PROPERTIES TIMEOUT 60)

# afpfs-ng socket wrappers: errors through errno, no SIGPIPE.
add_executable(afp_socket_tests AfpSocketTests.cpp)
target_include_directories(afp_socket_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
if(WIN32)
  target_link_libraries(afp_socket_tests PRIVATE ws2_32)
endif()
add_test(NAME afp_socket_tests COMMAND afp_socket_tests)

# libsmb2's smb2_close() on a failed connection, in the ESP32 and the PC copy.
foreach(copy components components_pc)
  add_executable(smb_close_tests_${copy} SmbCloseTests.cpp SmbCloseFake.c)
  target_include_directories(smb_close_tests_${copy} PRIVATE
      ${CMAKE_SOURCE_DIR}/${copy}/libsmb2/lib/
      ${CMAKE_SOURCE_DIR}/${copy}/libsmb2/include/
      ${CMAKE_SOURCE_DIR}/${copy}/libsmb2/include/smb2/
      ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
  )
  target_compile_definitions(smb_close_tests_${copy} PRIVATE _GNU_SOURCE HAVE_STDINT_H HAVE_POLL_H)
  if(WIN32)
    # As libsmb2's own CMakeLists.txt: MinGW has no poll.h
    target_include_directories(smb_close_tests_${copy} PRIVATE ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/msvc/)
    target_compile_definitions(smb_close_tests_${copy} PRIVATE WIN32_LEAN_AND_MEAN)
  endif()
  add_test(NAME smb_close_tests_${copy} COMMAND smb_close_tests_${copy})
endforeach()

# What libsmb2 sends to remove a directory, in the ESP32 and the PC copy.
# SmbRmdirFake.c compiles libsmb2.c itself. MinGW can't compile all of the ESP32 copy.
set(smb_copies components_pc)
if(NOT WIN32)
  list(APPEND smb_copies components)
endif()
foreach(copy ${smb_copies})
  file(GLOB smb_sources ${CMAKE_SOURCE_DIR}/${copy}/libsmb2/lib/*.c)
  list(FILTER smb_sources EXCLUDE REGEX "/(libsmb2|aes128ccm-test)\\.c$")
  set_source_files_properties(${smb_sources} PROPERTIES COMPILE_OPTIONS -w) # third-party code
  add_executable(smb_rmdir_tests_${copy} SmbRmdirTests.cpp SmbRmdirFake.c ${smb_sources})
  target_include_directories(smb_rmdir_tests_${copy} PRIVATE
      ${CMAKE_SOURCE_DIR}/${copy}/libsmb2/lib/
      ${CMAKE_SOURCE_DIR}/${copy}/libsmb2/include/
      ${CMAKE_SOURCE_DIR}/${copy}/libsmb2/include/smb2/
      ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
      $<TARGET_PROPERTY:smb2,INCLUDE_DIRECTORIES>
  )
  # The library's own settings, as found for this computer
  target_compile_definitions(smb_rmdir_tests_${copy} PRIVATE $<TARGET_PROPERTY:smb2,COMPILE_DEFINITIONS>)
  if(WIN32)
    target_link_libraries(smb_rmdir_tests_${copy} PRIVATE ws2_32)
  endif()
  add_test(NAME smb_rmdir_tests_${copy} COMMAND smb_rmdir_tests_${copy})
endforeach()

# What afpfs-ng leaves open after an error, over a loopback socket.
add_executable(afp_open_tests
    AFPOpenTests.cpp
    AFPOpenHelper.c
    AFPTestClient.c
)
target_include_directories(afp_open_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_open_tests PRIVATE afpfs_fn)
if(WIN32)
  # The helpers read the library's own headers, so they need the same shims.
  set_source_files_properties(AFPOpenHelper.c AFPTestClient.c PROPERTIES
      INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/include"
      COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.h"
  )
endif()
add_test(NAME afp_open_tests COMMAND afp_open_tests)
set_tests_properties(afp_open_tests PROPERTIES TIMEOUT 60)

# afpfs-ng server-reuse matching. server_match.c stands alone.
add_executable(afp_server_match_tests
    AFPServerMatchTests.cpp
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/server_match.c
)
target_include_directories(afp_server_match_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
add_test(NAME afp_server_match_tests COMMAND afp_server_match_tests)

# afpfs-ng's protocol code, built so that a misaligned access stops the program.
set(AFP_PROTOCOL_SOURCES ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/utils.c)
foreach(name attr desktop directory files fork login map replyblock server session volume)
  list(APPEND AFP_PROTOCOL_SOURCES ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/proto_${name}.c)
endforeach()
add_executable(afp_alignment_tests
    AFPAlignmentTests.cpp
    AFPAlignmentHelper.c
    AFPTestClient.c
    ${AFP_PROTOCOL_SOURCES}
)
set_property(TARGET afp_alignment_tests PROPERTY C_STANDARD 17) # as afpfs_fn
target_include_directories(afp_alignment_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_alignment_tests PRIVATE afpfs_fn)
# A trap needs no sanitizer library, which MinGW lacks.
set(AFP_ALIGNMENT_OPTIONS -w -fsanitize=alignment -fsanitize-undefined-trap-on-error)
if(WIN32)
  # The helpers and the library read its own headers, so they need the same shims.
  set_source_files_properties(AFPAlignmentHelper.c AFPTestClient.c ${AFP_PROTOCOL_SOURCES} PROPERTIES
      INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/include"
      COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.h"
  )
endif()
set_property(SOURCE ${AFP_PROTOCOL_SOURCES} APPEND PROPERTY COMPILE_OPTIONS ${AFP_ALIGNMENT_OPTIONS})
add_test(NAME afp_alignment_tests COMMAND afp_alignment_tests)
set_tests_properties(afp_alignment_tests PROPERTIES TIMEOUT 60)

# afpfs-ng operations below a folder that does not exist, over a loopback socket.
add_executable(afp_missing_parent_tests
    AFPMissingParentTests.cpp
    AFPMissingParentHelper.c
    AFPTestClient.c
)
target_include_directories(afp_missing_parent_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_missing_parent_tests PRIVATE afpfs_fn)
if(WIN32)
  # The helpers read the library's own headers, so they need the same shims.
  set_source_files_properties(AFPMissingParentHelper.c AFPTestClient.c PROPERTIES
      INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/include"
      COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.h"
  )
endif()
add_test(NAME afp_missing_parent_tests COMMAND afp_missing_parent_tests)
set_tests_properties(afp_missing_parent_tests PROPERTIES TIMEOUT 60)

# afpfs-ng's server list, over loopback sockets.
add_executable(afp_server_list_tests
    AfpServerListTests.cpp
    AfpServerListHelper.c
    AFPTestClient.c
)
target_include_directories(afp_server_list_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
    ${CMAKE_SOURCE_DIR}/include/
)
target_link_libraries(afp_server_list_tests PRIVATE afpfs_fn)
if(WIN32)
  # The helpers read the library's own headers, so they need the same shims.
  set_source_files_properties(AfpServerListHelper.c AFPTestClient.c PROPERTIES
      INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/include"
      COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.h"
  )
endif()
add_test(NAME afp_server_list_tests COMMAND afp_server_list_tests)
set_tests_properties(afp_server_list_tests PROPERTIES TIMEOUT 60)

# afpfs-ng reads that a server answers or refuses, over a loopback socket.
add_executable(afp_read_tests
    AFPReadTests.cpp
    AFPReadHelper.c
    AFPTestClient.c
)
target_include_directories(afp_read_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_read_tests PRIVATE afpfs_fn)
if(WIN32)
  # The helpers read the library's own headers, so they need the same shims.
  set_source_files_properties(AFPReadHelper.c AFPTestClient.c PROPERTIES
      INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/include"
      COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.h"
  )
endif()
add_test(NAME afp_read_tests COMMAND afp_read_tests)
set_tests_properties(afp_read_tests PROPERTIES TIMEOUT 60)

# afpfs-ng writes that a server accepts or refuses, over a loopback socket.
add_executable(afp_write_tests
    AFPWriteTests.cpp
    AFPWriteHelper.c
    AFPTestClient.c
)
target_include_directories(afp_write_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_write_tests PRIVATE afpfs_fn)
if(WIN32)
  # The helpers read the library's own headers, so they need the same shims.
  set_source_files_properties(AFPWriteHelper.c AFPTestClient.c PROPERTIES
      INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/include"
      COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.h"
  )
endif()
add_test(NAME afp_write_tests COMMAND afp_write_tests)
set_tests_properties(afp_write_tests PROPERTIES TIMEOUT 60)

# AFPSession's use counting, against a fake bridge defined in the test.
# UNIT_TESTS keeps debug.h from pulling in utils.h, which is not linked here.
add_executable(afp_session_tests
    AFPSessionTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/afp/AFPClient.cpp
    ${CMAKE_SOURCE_DIR}/lib/afp/AFPSession.cpp
)
target_compile_definitions(afp_session_tests PRIVATE UNIT_TESTS)
target_include_directories(afp_session_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/lib/afp/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_session_tests PRIVATE pthread)
add_test(NAME afp_session_tests COMMAND afp_session_tests)

# AFPFile and the directory functions, against the same fake bridge.
add_executable(afp_file_tests
    AFPFileTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/afp/AFPClient.cpp
    ${CMAKE_SOURCE_DIR}/lib/afp/AFPSession.cpp
    ${CMAKE_SOURCE_DIR}/lib/afp/AFPFile.cpp
)
target_compile_definitions(afp_file_tests PRIVATE UNIT_TESTS)
target_include_directories(afp_file_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/lib/afp/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_file_tests PRIVATE pthread)
add_test(NAME afp_file_tests COMMAND afp_file_tests)

# The C bridge over the real library, against a server on a loopback socket.
add_executable(afp_bridge_tests
    AFPBridgeTests.cpp
    AFPBridgeHelper.c
    AFPTestClient.c
)
target_include_directories(afp_bridge_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_bridge_tests PRIVATE afp_bridge afpfs_fn)
if(WIN32)
  # The helpers read the library's own headers, so they need the same shims.
  set_source_files_properties(AFPBridgeHelper.c AFPTestClient.c PROPERTIES
      INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/include"
      COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/components/afpfs-ng/win32/win32_compat.h"
  )
endif()
add_test(NAME afp_bridge_tests COMMAND afp_bridge_tests)
set_tests_properties(afp_bridge_tests PROPERTIES TIMEOUT 60)

# Starting the library and logging in through the C bridge. The bridge has to be
# the library's only client, so this does without AFPTestClient.c.
add_executable(afp_bridge_login_tests AFPBridgeLoginTests.cpp)
target_include_directories(afp_bridge_login_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components/afpfs-ng/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_bridge_login_tests PRIVATE afp_bridge afpfs_fn)
add_test(NAME afp_bridge_login_tests COMMAND afp_bridge_login_tests)
set_tests_properties(afp_bridge_login_tests PROPERTIES TIMEOUT 60)

# AFPSession over the real bridge and a real server. Skips unless AFP_TEST_HOST
# is set in the environment.
add_executable(afp_session_live_tests
    AFPSessionLiveTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/afp/AFPClient.cpp
    ${CMAKE_SOURCE_DIR}/lib/afp/AFPSession.cpp
    ${CMAKE_SOURCE_DIR}/lib/afp/AFPFile.cpp
)
target_compile_definitions(afp_session_live_tests PRIVATE UNIT_TESTS)
target_include_directories(afp_session_live_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_link_libraries(afp_session_live_tests PRIVATE afp_bridge pthread)
add_test(NAME afp_session_live_tests COMMAND afp_session_live_tests)
set_tests_properties(afp_session_live_tests PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

add_executable(afp_path_tests AFPPathTests.cpp ${CMAKE_SOURCE_DIR}/lib/afp/AFPPath.cpp)
target_include_directories(afp_path_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/afp/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
add_test(NAME afp_path_tests COMMAND afp_path_tests)

# The N: device's AFP scheme: once against the fake bridge, and once against a
# real server, which skips unless AFP_TEST_HOST is set in the environment.
add_executable(afp_protocol_tests AFPProtocolTests.cpp)
add_executable(afp_protocol_live_tests AFPProtocolLiveTests.cpp)
foreach(test afp_protocol_tests afp_protocol_live_tests)
  target_sources(${test} PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/network-protocol/AFP.cpp
      ${CMAKE_SOURCE_DIR}/lib/network-protocol/FS.cpp
      ${CMAKE_SOURCE_DIR}/lib/network-protocol/Protocol.cpp
      ${CMAKE_SOURCE_DIR}/lib/network-protocol/TCP.cpp      # Protocol.cpp casts to it
      ${CMAKE_SOURCE_DIR}/lib/afp/AFPClient.cpp
      ${CMAKE_SOURCE_DIR}/lib/afp/AFPSession.cpp
      ${CMAKE_SOURCE_DIR}/lib/afp/AFPFile.cpp
      ${CMAKE_SOURCE_DIR}/lib/afp/AFPPath.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
      ${CMAKE_SOURCE_DIR}/lib/compat/compat_inet.c
      ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
  )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(${test} PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
    )
  endif()
  target_include_directories(${test} BEFORE PRIVATE
      ${CMAKE_SOURCE_DIR}/tests/tcp_harness/    # first: replaces fnTcpClient.h, fnTcpServer.h, bus.h
      ${CMAKE_CURRENT_SOURCE_DIR}
      ${CMAKE_SOURCE_DIR}/lib/network-protocol/
      ${CMAKE_SOURCE_DIR}/lib/afp/
      ${CMAKE_SOURCE_DIR}/lib/utils/
      ${CMAKE_SOURCE_DIR}/lib/sam/
      ${CMAKE_SOURCE_DIR}/lib/compat/
      ${CMAKE_SOURCE_DIR}/include/
      ${CMAKE_SOURCE_DIR}/components_pc/        # doctest
      ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h on Windows
      ${MBEDTLS_INCLUDE_DIR}
  )
  target_compile_definitions(${test} PRIVATE UNIT_TESTS)
  target_link_libraries(${test} PRIVATE ${CRYPTO_LIBS} pthread)
  if(WIN32)
    target_link_libraries(${test} PRIVATE ws2_32 bcrypt)
  endif()
  add_test(NAME ${test} COMMAND ${test})
endforeach()
target_link_libraries(afp_protocol_live_tests PRIVATE afp_bridge)
set_tests_properties(afp_protocol_live_tests PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

# A host slot's AFP file system, in the same two ways.
add_executable(afp_file_system_tests AFPFileSystemTests.cpp)
add_executable(afp_file_system_live_tests AFPFileSystemLiveTests.cpp)
foreach(test afp_file_system_tests afp_file_system_live_tests)
  target_sources(${test} PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsAFP.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFileAFP.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
      ${CMAKE_SOURCE_DIR}/lib/afp/AFPClient.cpp
      ${CMAKE_SOURCE_DIR}/lib/afp/AFPSession.cpp
      ${CMAKE_SOURCE_DIR}/lib/afp/AFPFile.cpp
      ${CMAKE_SOURCE_DIR}/lib/afp/AFPPath.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
      ${CMAKE_SOURCE_DIR}/lib/compat/compat_inet.c
      ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
  )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(${test} PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
    )
  endif()
  target_include_directories(${test} PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/
      ${CMAKE_SOURCE_DIR}/lib/afp/
      ${CMAKE_SOURCE_DIR}/lib/utils/
      ${CMAKE_SOURCE_DIR}/lib/sam/
      ${CMAKE_SOURCE_DIR}/lib/compat/
      ${CMAKE_SOURCE_DIR}/include/
      ${CMAKE_SOURCE_DIR}/components_pc/        # doctest
      ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h on Windows
      ${MBEDTLS_INCLUDE_DIR}
  )
  # BUILD_ATARI: fnio.h then uses FileHandler, not stdio
  target_compile_definitions(${test} PRIVATE UNIT_TESTS BUILD_ATARI)
  target_link_libraries(${test} PRIVATE ${CRYPTO_LIBS} pthread)
  if(WIN32)
    target_link_libraries(${test} PRIVATE ws2_32 bcrypt)
  endif()
  add_test(NAME ${test} COMMAND ${test})
endforeach()
target_link_libraries(afp_file_system_live_tests PRIVATE afp_bridge)
set_tests_properties(afp_file_system_live_tests PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)

# ------------------------------------------------------------------------------
# Atari cassette rewind: record durations (lib/media/atari/casTape.h), and the
# request and the trail of played boundaries (lib/device/sio/cassette*.h). None
# of them touches the bus, a file or the RTOS, so they are driven here directly.
# ------------------------------------------------------------------------------
add_executable(cassette_tests
    CasTapeTests.cpp
    CassetteRewindRequestTests.cpp
    CassetteTrailTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/sio/cassetteTrail.cpp
)

target_include_directories(cassette_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

add_test(NAME cassette_tests COMMAND cassette_tests)

# ------------------------------------------------------------------------------
# A8CAS `fsk ` chunk interpretation for basic (non-progressive) FSK playback
# (lib/media/atari/casFSK.h/.cpp). Pure/host-buildable: no ESP-IDF, no RMT, no
# file ownership -- driven here directly via an in-memory FSKReadFn fixture.
# ------------------------------------------------------------------------------
add_executable(casfsk_tests
    CasFSKTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/atari/casFSK.cpp
)

target_include_directories(casfsk_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

add_test(NAME casfsk_tests COMMAND casfsk_tests)

# ------------------------------------------------------------------------------
# Progressive FSK loading: the value-to-symbol encoder (casFSK.h) and the loader
# (lib/media/atari/casFSKLoader.h), driven over synthetic images.
# ------------------------------------------------------------------------------
find_package(Threads REQUIRED)

add_executable(casfskloader_tests
    CasFSKLoaderTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/atari/casFSK.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/atari/casFSKLoader.cpp
)

target_include_directories(casfskloader_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/include/         # global_types.h
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

target_link_libraries(casfskloader_tests PRIVATE Threads::Threads)

add_test(NAME casfskloader_tests COMMAND casfskloader_tests)

# ------------------------------------------------------------------------------
# Reading a file that can lose its position (lib/device/sio/cassetteFSKRead.h),
# alone and under the loader, over a fake cursor-based remote file.
# ------------------------------------------------------------------------------
add_executable(cassettefskread_tests
    CassetteFSKReadTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/sio/cassetteFSKRead.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/atari/casFSK.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/atari/casFSKLoader.cpp
)

target_include_directories(cassettefskread_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/include/         # global_types.h
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)

add_test(NAME cassettefskread_tests COMMAND cassettefskread_tests)

# ------------------------------------------------------------------------------
# The N: TCP protocol (lib/network-protocol/TCP.cpp) over the fake socket in
# tcp_harness/.
# ------------------------------------------------------------------------------
add_executable(tcp_protocol_tests
    TCPProtocolTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/TCP.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/Protocol.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_inet.c
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(tcp_protocol_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_include_directories(tcp_protocol_tests BEFORE PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/tcp_harness/    # first: replaces fnTcpClient.h, fnTcpServer.h, bus.h
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/        # doctest
    ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h on Windows
    ${MBEDTLS_INCLUDE_DIR}
)
target_compile_definitions(tcp_protocol_tests PRIVATE UNIT_TESTS)
target_link_libraries(tcp_protocol_tests PRIVATE ${CRYPTO_LIBS})
if(WIN32)
  target_link_libraries(tcp_protocol_tests PRIVATE ws2_32 bcrypt)
endif()

add_test(NAME tcp_protocol_tests COMMAND tcp_protocol_tests)

# ------------------------------------------------------------------------------
# The N: TLS protocol (lib/network-protocol/TLS.cpp) over the fake session in
# tcp_harness/.
# ------------------------------------------------------------------------------
add_executable(tls_protocol_tests
    TLSProtocolTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/TLS.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/TCP.cpp      # Protocol.cpp casts to it
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/Protocol.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_inet.c
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(tls_protocol_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_include_directories(tls_protocol_tests BEFORE PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/tcp_harness/    # first: replaces fnTcpClient*.h, fnTcpServer.h, bus.h
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/        # doctest
    ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h on Windows
    ${MBEDTLS_INCLUDE_DIR}
)
target_compile_definitions(tls_protocol_tests PRIVATE UNIT_TESTS)
target_link_libraries(tls_protocol_tests PRIVATE ${CRYPTO_LIBS})
if(WIN32)
  target_link_libraries(tls_protocol_tests PRIVATE ws2_32 bcrypt)
endif()

add_test(NAME tls_protocol_tests COMMAND tls_protocol_tests)

# ------------------------------------------------------------------------------
# The N: UDP protocol (lib/network-protocol/UDP.cpp) over the fake socket in
# tcp_harness/.
# ------------------------------------------------------------------------------
add_executable(udp_protocol_tests
    UDPProtocolTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/UDP.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/TCP.cpp      # Protocol.cpp casts to it
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/Protocol.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_inet.c
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(udp_protocol_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_include_directories(udp_protocol_tests BEFORE PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/tcp_harness/    # first: replaces fnUDP.h, fnDNS.h, fnTcpClient.h, fnTcpServer.h, bus.h
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/        # doctest
    ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h on Windows
    ${MBEDTLS_INCLUDE_DIR}
)
target_compile_definitions(udp_protocol_tests PRIVATE UNIT_TESTS)
target_link_libraries(udp_protocol_tests PRIVATE ${CRYPTO_LIBS})
if(WIN32)
  target_link_libraries(udp_protocol_tests PRIVATE ws2_32 bcrypt)
endif()

add_test(NAME udp_protocol_tests COMMAND udp_protocol_tests)

# ------------------------------------------------------------------------------
# NetworkProtocolFS::open() unmounts when the open fails (#1837), through a
# test subclass; tcp_harness/ stands in for the bus.
# ------------------------------------------------------------------------------
add_executable(fs_protocol_tests
    ProtocolFSTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/FS.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/Protocol.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/TCP.cpp      # Protocol.cpp casts to it
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_inet.c
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(fs_protocol_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_include_directories(fs_protocol_tests BEFORE PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/tcp_harness/    # first: replaces fnTcpClient.h, fnTcpServer.h, bus.h
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/        # doctest
    ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h on Windows
    ${MBEDTLS_INCLUDE_DIR}
)
target_compile_definitions(fs_protocol_tests PRIVATE UNIT_TESTS)
target_link_libraries(fs_protocol_tests PRIVATE ${CRYPTO_LIBS})
if(WIN32)
  target_link_libraries(fs_protocol_tests PRIVATE ws2_32 bcrypt)
endif()

add_test(NAME fs_protocol_tests COMMAND fs_protocol_tests)

# ------------------------------------------------------------------------------
# When the N: HTTP protocol sends a request, and how often; http_harness/ stands
# in for the HTTP client and records each request.
# ------------------------------------------------------------------------------
add_executable(http_protocol_tests
    HTTPProtocolTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/HTTP.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/FS.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/Protocol.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/TCP.cpp      # Protocol.cpp casts to it
    ${CMAKE_SOURCE_DIR}/lib/webdav/WebDAV.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_inet.c
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(http_protocol_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_include_directories(http_protocol_tests BEFORE PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/http_harness/   # first: replaces mgHttpClient.h
    ${CMAKE_SOURCE_DIR}/tests/tcp_harness/    # replaces fnTcpClient.h, fnTcpServer.h, bus.h
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/webdav/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/        # doctest
    ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h on Windows
    ${MBEDTLS_INCLUDE_DIR}
)
target_compile_definitions(http_protocol_tests PRIVATE UNIT_TESTS)
target_link_libraries(http_protocol_tests PRIVATE expat ${CRYPTO_LIBS})
if(WIN32)
  target_link_libraries(http_protocol_tests PRIVATE ws2_32 bcrypt)
endif()

add_test(NAME http_protocol_tests COMMAND http_protocol_tests)

# ------------------------------------------------------------------------------
# N: S3: whose credentials sign, how listed names decode; http_harness/ records
# each request.
# ------------------------------------------------------------------------------
add_executable(s3_protocol_tests
    S3ProtocolTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/S3.cpp
    ${CMAKE_SOURCE_DIR}/lib/fntext/fn_sanitize.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/FS.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/Protocol.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/TCP.cpp      # Protocol.cpp casts to it
    ${CMAKE_SOURCE_DIR}/lib/encoding/hash.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_inet.c
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(s3_protocol_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_include_directories(s3_protocol_tests BEFORE PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/http_harness/   # first: replaces mgHttpClient.h
    ${CMAKE_SOURCE_DIR}/tests/tcp_harness/    # replaces fnTcpClient.h, fnTcpServer.h, bus.h
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/config/
    ${CMAKE_SOURCE_DIR}/lib/device/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/        # doctest
    ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h on Windows
    ${MBEDTLS_INCLUDE_DIR}
)
target_compile_definitions(s3_protocol_tests PRIVATE UNIT_TESTS)
target_compile_options(s3_protocol_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})
target_link_libraries(s3_protocol_tests PRIVATE ${CRYPTO_LIBS})
if(WIN32)
  target_link_libraries(s3_protocol_tests PRIVATE ws2_32 bcrypt)
endif()

add_test(NAME s3_protocol_tests COMMAND s3_protocol_tests)

# ------------------------------------------------------------------------------
# The events an N: ICAL view lists; http_harness/ serves the feed.
# ------------------------------------------------------------------------------
add_executable(ical_protocol_tests
    ICALProtocolTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/ICAL.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/Calendar.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/calendar_draft.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/FS.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/Protocol.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/TCP.cpp      # Protocol.cpp casts to it
    ${CMAKE_SOURCE_DIR}/lib/utils/fn_time.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_inet.c
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(ical_protocol_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_include_directories(ical_protocol_tests BEFORE PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/http_harness/   # first: replaces mgHttpClient.h
    ${CMAKE_SOURCE_DIR}/tests/tcp_harness/    # replaces fnTcpClient.h, fnTcpServer.h, bus.h
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/config/
    ${CMAKE_SOURCE_DIR}/lib/device/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/        # doctest
    ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h on Windows
    ${MBEDTLS_INCLUDE_DIR}
)
target_compile_definitions(ical_protocol_tests PRIVATE UNIT_TESTS)
target_compile_options(ical_protocol_tests PRIVATE -U${FUJINET_BUILD_PLATFORM})
target_link_libraries(ical_protocol_tests PRIVATE ${CRYPTO_LIBS})
if(WIN32)
  target_link_libraries(ical_protocol_tests PRIVATE ws2_32 bcrypt)
endif()

add_test(NAME ical_protocol_tests COMMAND ical_protocol_tests)

# libnfs's file position after reads that it splits up. NfsReadPositionFake.c
# compiles libnfs.c itself, with the library's own settings.
add_executable(nfs_read_position_tests NfsReadPositionTests.cpp NfsReadPositionFake.c)
target_include_directories(nfs_read_position_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/components_pc/libnfs/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
    $<TARGET_PROPERTY:nfs,INCLUDE_DIRECTORIES>
)
target_compile_definitions(nfs_read_position_tests PRIVATE $<TARGET_PROPERTY:nfs,COMPILE_DEFINITIONS>)
target_link_libraries(nfs_read_position_tests PRIVATE nfs)
add_test(NAME nfs_read_position_tests COMMAND nfs_read_position_tests)

# ------------------------------------------------------------------------------
# The N: SMB protocol (lib/network-protocol/SMB.cpp) and FileSystemSMB
# (lib/FileSystem/fnFsSMB.cpp) against bad URLs and an unreachable server.
# ------------------------------------------------------------------------------
add_executable(smb_protocol_tests
    SMBProtocolTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/SMB.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/FS.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/Protocol.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/TCP.cpp      # Protocol.cpp casts to it
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSMB.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFileSMB.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_inet.c
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(smb_protocol_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_include_directories(smb_protocol_tests BEFORE PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/tcp_harness/    # first: replaces fnTcpClient.h, fnTcpServer.h, bus.h
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/        # doctest
    ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/
    ${MBEDTLS_INCLUDE_DIR}
)
target_compile_definitions(smb_protocol_tests PRIVATE UNIT_TESTS)
target_link_libraries(smb_protocol_tests PRIVATE smb2 ${CRYPTO_LIBS})
# LeakSanitizer, for the FileSystemSMB leak test
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_compile_options(smb_protocol_tests PRIVATE -fsanitize=address)
  target_link_options(smb_protocol_tests PRIVATE -fsanitize=address)
endif()
if(WIN32)
  target_link_libraries(smb_protocol_tests PRIVATE ws2_32 bcrypt)
endif()

add_test(NAME smb_protocol_tests COMMAND smb_protocol_tests)

# The same code removing folders, against a server faked in SmbRemoveTests.cpp.
get_target_property(SMB_SOURCES smb_protocol_tests SOURCES)
list(REMOVE_ITEM SMB_SOURCES SMBProtocolTests.cpp)
add_executable(smb_remove_tests SmbRemoveTests.cpp ${SMB_SOURCES})
target_include_directories(smb_remove_tests BEFORE PRIVATE
    $<TARGET_PROPERTY:smb_protocol_tests,INCLUDE_DIRECTORIES>
)
target_compile_definitions(smb_remove_tests PRIVATE UNIT_TESTS)
target_link_libraries(smb_remove_tests PRIVATE smb2 ${CRYPTO_LIBS})
if(WIN32)
  target_link_libraries(smb_remove_tests PRIVATE ws2_32 bcrypt)
endif()

add_test(NAME smb_remove_tests COMMAND smb_remove_tests)

# ------------------------------------------------------------------------------
# The N: TELNET protocol (lib/network-protocol/Telnet.cpp, on TCP.cpp) over the
# fake socket in tcp_harness/.
# ------------------------------------------------------------------------------
add_executable(telnet_protocol_tests
    TelnetProtocolTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/TCP.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/Telnet.cpp
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/Protocol.cpp
    ${CMAKE_SOURCE_DIR}/lib/telnet/libtelnet.c
    ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
    ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_inet.c
    ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(telnet_protocol_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_include_directories(telnet_protocol_tests BEFORE PRIVATE
    ${CMAKE_SOURCE_DIR}/tests/tcp_harness/    # first: replaces fnTcpClient.h, fnTcpServer.h, bus.h
    ${CMAKE_SOURCE_DIR}/lib/network-protocol/
    ${CMAKE_SOURCE_DIR}/lib/telnet/
    ${CMAKE_SOURCE_DIR}/lib/device/fujiDevice/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/sam/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/components_pc/        # doctest
    ${CMAKE_SOURCE_DIR}/components_pc/libsmb2/include/   # asprintf.h on Windows
    ${MBEDTLS_INCLUDE_DIR}
)
target_compile_definitions(telnet_protocol_tests PRIVATE UNIT_TESTS)
target_link_libraries(telnet_protocol_tests PRIVATE ${CRYPTO_LIBS})
if(WIN32)
  target_link_libraries(telnet_protocol_tests PRIVATE ws2_32 bcrypt)
endif()

add_test(NAME telnet_protocol_tests COMMAND telnet_protocol_tests)

# ------------------------------------------------------------------------------
# lib/stuffit: unsit is a host CLI over the library. The sample tests compare
# it against unar and ndif2raw; they need -DSIT_SAMPLES_DIR / -DNDIF2RAW_DIR
# (or the same environment variables) and are skipped otherwise.
# ------------------------------------------------------------------------------
add_executable(unsit
    unsit.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/stuffit.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_io.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_crc16.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_rle90.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_lzw.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_prefixcode.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_huffman.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_lzh13.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_bwt.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_arsenic.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/binhex.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/ndif.c
)
target_include_directories(unsit PRIVATE ${CMAKE_SOURCE_DIR}/lib/)

find_program(UNAR_EXECUTABLE unar)
if(NOT DEFINED SIT_SAMPLES_DIR)
  set(SIT_SAMPLES_DIR "$ENV{SIT_SAMPLES_DIR}")
endif()

if(UNAR_EXECUTABLE AND SIT_SAMPLES_DIR AND EXISTS "${SIT_SAMPLES_DIR}")
  add_test(NAME stuffit_sample_tests
    COMMAND ${CMAKE_COMMAND} -E env
      "UNSIT_BIN=$<TARGET_FILE:unsit>"
      "UNAR_BIN=${UNAR_EXECUTABLE}"
      "SIT_SAMPLES_DIR=${SIT_SAMPLES_DIR}"
      bash ${CMAKE_CURRENT_SOURCE_DIR}/stuffit_test.sh
  )
  set_tests_properties(stuffit_sample_tests PROPERTIES DEPENDS unsit)
else()
  message(STATUS "unar or SIT_SAMPLES_DIR not found - skipping stuffit_sample_tests")
endif()

add_executable(ndif_blocks_test
    ndif_blocks_test.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/stuffit.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_io.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_crc16.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_rle90.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_lzw.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_prefixcode.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_huffman.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_lzh13.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_bwt.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/sit_arsenic.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/binhex.c
    ${CMAKE_SOURCE_DIR}/lib/stuffit/ndif.c
)
target_include_directories(ndif_blocks_test PRIVATE ${CMAKE_SOURCE_DIR}/lib/)

find_program(NDIF2RAW_MAKE make)
if(NOT DEFINED NDIF2RAW_DIR)
  set(NDIF2RAW_DIR "$ENV{NDIF2RAW_DIR}")
endif()
set(NOW_SOFTWARE_SIT "${SIT_SAMPLES_DIR}/Now_Software.sit")

if(UNAR_EXECUTABLE AND NDIF2RAW_MAKE AND NDIF2RAW_DIR AND EXISTS "${NDIF2RAW_DIR}" AND EXISTS "${NOW_SOFTWARE_SIT}")
  add_test(NAME ndif_sample_tests
    COMMAND ${CMAKE_COMMAND} -E env
      "UNSIT_BIN=$<TARGET_FILE:unsit>"
      "NDIF_BLOCKS_TEST_BIN=$<TARGET_FILE:ndif_blocks_test>"
      "UNAR_BIN=${UNAR_EXECUTABLE}"
      "MAKE_BIN=${NDIF2RAW_MAKE}"
      "NDIF2RAW_DIR=${NDIF2RAW_DIR}"
      "NOW_SOFTWARE_SIT=${NOW_SOFTWARE_SIT}"
      bash ${CMAKE_CURRENT_SOURCE_DIR}/ndif_test.sh
  )
  set_tests_properties(ndif_sample_tests PROPERTIES DEPENDS unsit)
else()
  message(STATUS "unar, make, NDIF2RAW_DIR or Now_Software.sit not found - skipping ndif_sample_tests")
endif()

# Real PC client and Mongoose over a bounded loopback TCP fixture.
# The fixture uses select on subprocess pipes, available on POSIX hosts.
if(UNIX)
  add_executable(mg_http_completion_probe
      MgHttpCompletionProbe.cpp
      ${CMAKE_SOURCE_DIR}/lib/http/mgHttpClient.cpp
      ${CMAKE_SOURCE_DIR}/components_pc/mongoose/mongoose.c
  )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(mg_http_completion_probe PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
    )
  endif()
  target_include_directories(mg_http_completion_probe PRIVATE
      ${CMAKE_SOURCE_DIR}/include/
      ${CMAKE_SOURCE_DIR}/lib/http/
      ${CMAKE_SOURCE_DIR}/lib/hardware/
      ${CMAKE_SOURCE_DIR}/lib/utils/
      ${CMAKE_SOURCE_DIR}/lib/compat/
      ${CMAKE_SOURCE_DIR}/components_pc/mongoose/
      ${MBEDTLS_INCLUDE_DIR}
  )
  target_compile_definitions(mg_http_completion_probe PRIVATE UNIT_TESTS)
  target_link_libraries(mg_http_completion_probe PRIVATE ${CRYPTO_LIBS})
  add_test(NAME mg_http_completion_tests COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/mg_http_completion_test.py
      $<TARGET_FILE:mg_http_completion_probe>)
  set_tests_properties(mg_http_completion_tests PROPERTIES TIMEOUT 25)
endif()

# The real PC TLS client (lib/tcpip/fnTcpClientSecure.cpp) and Mongoose against
# loopback servers that never complete a handshake. POSIX sockets.
if(UNIX)
  add_executable(tls_client_tests TLSClientTests.cpp)
  target_link_libraries(tls_client_tests PRIVATE ftp_client_under_test) # has both, see below
  add_test(NAME tls_client_tests COMMAND tls_client_tests)
  set_tests_properties(tls_client_tests PROPERTIES TIMEOUT 25)
endif()

# ------------------------------------------------------------------------------
# lib/tcpip/fnTcpClient.cpp against a loopback connection. POSIX sockets.
# ------------------------------------------------------------------------------
if(UNIX)
  add_executable(tcp_client_tests
      TcpClientTests.cpp
      ${CMAKE_SOURCE_DIR}/lib/tcpip/fnTcpClient.cpp
      ${CMAKE_SOURCE_DIR}/lib/tcpip/fnDNS.cpp
      ${CMAKE_SOURCE_DIR}/lib/compat/compat_inet.c
  )
  target_include_directories(tcp_client_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/include/
      ${CMAKE_SOURCE_DIR}/lib/tcpip/
      ${CMAKE_SOURCE_DIR}/lib/compat/
      ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
  )
  target_compile_definitions(tcp_client_tests PRIVATE UNIT_TESTS)
  add_test(NAME tcp_client_tests COMMAND tcp_client_tests)
  set_tests_properties(tcp_client_tests PROPERTIES TIMEOUT 25)
endif()

# ------------------------------------------------------------------------------
# lib/ftp/fnFTP.cpp against a small FTP server on loopback, in clear text and
# with TLS. POSIX sockets.
# ------------------------------------------------------------------------------
if(UNIX)
  find_package(Threads REQUIRED)
  # The FTP client and what it needs to link
  add_library(ftp_client_under_test STATIC
      ${CMAKE_SOURCE_DIR}/lib/ftp/fnFTP.cpp
      ${CMAKE_SOURCE_DIR}/lib/ftp/FtpConnection.cpp
      ${CMAKE_SOURCE_DIR}/lib/tcpip/fnTcpClient.cpp
      ${CMAKE_SOURCE_DIR}/lib/tcpip/fnTcpClientSecure.cpp
      ${CMAKE_SOURCE_DIR}/lib/tcpip/fnTcpServer.cpp
      ${CMAKE_SOURCE_DIR}/lib/tcpip/fnDNS.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/peoples_url_parser.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/string_utils.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/utils.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/U8Char.cpp
      ${CMAKE_SOURCE_DIR}/lib/utils/punycode.cpp
      ${CMAKE_SOURCE_DIR}/lib/compat/compat_gettimeofday.c
      ${CMAKE_SOURCE_DIR}/lib/compat/compat_inet.c
      ${CMAKE_SOURCE_DIR}/components_pc/mongoose/mongoose.c
  )
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_sources(ftp_client_under_test PRIVATE
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
        ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
    )
  endif()
  target_include_directories(ftp_client_under_test PUBLIC
      ${CMAKE_SOURCE_DIR}/include/
      ${CMAKE_SOURCE_DIR}/lib/ftp/
      ${CMAKE_SOURCE_DIR}/lib/tcpip/
      ${CMAKE_SOURCE_DIR}/lib/network-protocol/
      ${CMAKE_SOURCE_DIR}/lib/hardware/
      ${CMAKE_SOURCE_DIR}/lib/utils/
      ${CMAKE_SOURCE_DIR}/lib/compat/
      ${CMAKE_SOURCE_DIR}/lib/sam/
      ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
      ${CMAKE_SOURCE_DIR}/components_pc/mongoose/
      ${CMAKE_SOURCE_DIR}/tests/tcp_harness/   # last: only for bus.h
      ${MBEDTLS_INCLUDE_DIR}
  )
  target_compile_definitions(ftp_client_under_test PUBLIC UNIT_TESTS)
  target_link_libraries(ftp_client_under_test PUBLIC Threads::Threads ${CRYPTO_LIBS})

  add_executable(ftp_client_tests FtpClientTests.cpp)
  target_link_libraries(ftp_client_tests PRIVATE ftp_client_under_test)
  add_test(NAME ftp_client_tests COMMAND ftp_client_tests)
  set_tests_properties(ftp_client_tests PROPERTIES TIMEOUT 25)

  add_executable(ftps_client_tests FtpsClientTests.cpp)
  target_link_libraries(ftps_client_tests PRIVATE ftp_client_under_test)
  add_test(NAME ftps_client_tests COMMAND ftps_client_tests)
  set_tests_properties(ftps_client_tests PROPERTIES TIMEOUT 25)

  add_executable(ftp_stream_tests
      FtpStreamTests.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFileMem.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsFTP.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
      ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFileFTP.cpp
  )
  target_include_directories(ftp_stream_tests PRIVATE ${CMAKE_SOURCE_DIR}/lib/FileSystem/)
  # BUILD_ATARI: fnio.h then uses FileHandler, not stdio
  target_compile_definitions(ftp_stream_tests PRIVATE BUILD_ATARI)
  target_link_libraries(ftp_stream_tests PRIVATE ftp_client_under_test)
  add_test(NAME ftp_stream_tests COMMAND ftp_stream_tests)
  set_tests_properties(ftp_stream_tests PROPERTIES TIMEOUT 25)

  target_link_libraries(ftp_stream_tests PRIVATE url_parser_utils)
endif()

add_executable(file_handler_seek_tests
    FileHandlerSeekTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFile.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFileMem.cpp
)
target_include_directories(file_handler_seek_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/components_pc/   # doctest
)
target_compile_definitions(file_handler_seek_tests PRIVATE UNIT_TESTS)
add_test(NAME file_handler_seek_tests COMMAND file_handler_seek_tests)

# ------------------------------------------------------------------------------
# RunCPM's FujiNet disk layer (lib/runcpm/abstraction_fujinet_disk.h) over a
# local directory through FileSystemSDFAT. See fssd_listing_tests above.
# ------------------------------------------------------------------------------
add_executable(runcpm_disk_tests
    RunCPMDiskTests.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFS.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnFsSD.cpp
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/fnDirCache.cpp
)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(runcpm_disk_tests PRIVATE
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcpy.c
      ${CMAKE_SOURCE_DIR}/lib/compat/strlcat.c
  )
endif()

target_compile_definitions(runcpm_disk_tests PRIVATE UNIT_TESTS FNIO_IS_STDIO)

target_include_directories(runcpm_disk_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/      # debug.h, global_types.h
    ${CMAKE_SOURCE_DIR}/lib/runcpm/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/components_pc/
)

add_test(NAME runcpm_disk_tests COMMAND runcpm_disk_tests)

include(highscore/HighScoreTests.cmake)

# ------------------------------------------------------------------------------
# Block reads and writes through the real lynxDisk, on temporary files.
# Not on Windows: closes are checked with fcntl().
# ------------------------------------------------------------------------------
if(FUJINET_TARGET STREQUAL "LYNX" AND NOT WIN32)
  add_executable(lynx_disk_tests
    LynxDiskTests.cpp
    lynxDiskStubs.cpp
    channelStubs.cpp
    ${CMAKE_SOURCE_DIR}/lib/device/comlynx/disk.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/comlynx/FujiLynxPacket.cpp
    ${CMAKE_SOURCE_DIR}/lib/bus/DaisyChain.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/media.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/DiskMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/BlockMedia.cpp
    ${CMAKE_SOURCE_DIR}/lib/media/disk/LynxImage.cpp
    ${CMAKE_SOURCE_DIR}/components/lz4/lib/lz4.c
  )
  target_compile_definitions(lynx_disk_tests PRIVATE UNIT_TESTS)
  target_include_directories(lynx_disk_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include/
    ${CMAKE_SOURCE_DIR}/lib/
    ${CMAKE_SOURCE_DIR}/lib/bus/
    ${CMAKE_SOURCE_DIR}/lib/bus/comlynx/
    ${CMAKE_SOURCE_DIR}/lib/device/
    ${CMAKE_SOURCE_DIR}/lib/device/comlynx/
    ${CMAKE_SOURCE_DIR}/lib/device/FujiDiskDrive/
    ${CMAKE_SOURCE_DIR}/lib/hardware/
    ${CMAKE_SOURCE_DIR}/lib/media/
    ${CMAKE_SOURCE_DIR}/lib/FileSystem/
    ${CMAKE_SOURCE_DIR}/lib/fuji/
    ${CMAKE_SOURCE_DIR}/lib/compat/
    ${CMAKE_SOURCE_DIR}/lib/utils/
    ${CMAKE_SOURCE_DIR}/lib/tcpip/
    ${CMAKE_SOURCE_DIR}/components/lz4/lib/
    ${CMAKE_SOURCE_DIR}/components_pc/
  )
  add_test(NAME lynx_disk_tests COMMAND lynx_disk_tests)
endif()
