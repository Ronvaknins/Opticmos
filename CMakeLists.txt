cmake_minimum_required(VERSION 3.25...3.31)

project(Opticmos
    VERSION 0.1.1
    DESCRIPTION "Open-source multi-channel ingest recorder"
    HOMEPAGE_URL "https://github.com/Ronvaknins/Opticmos"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(OPTICMOS_WITH_DECKLINK "Build Blackmagic DeckLink capture support" ON)
option(OPTICMOS_BUILD_APP "Build the Qt desktop application" ON)
option(OPTICMOS_BUILD_TESTS "Build the test suite" ON)

if(NOT WIN32)
    # The engine is written to be portable, but capture (DeckLink COM), crash
    # dumps and power management are only implemented for Windows so far.
    message(WARNING "Opticmos currently targets Windows; other platforms are untested.")
    set(OPTICMOS_WITH_DECKLINK OFF CACHE BOOL "" FORCE)
endif()

# All executables and the DLLs they need land in one folder so the build tree
# is directly runnable.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")

include(OpticmosCompilerOptions)
find_package(FFmpeg REQUIRED COMPONENTS avcodec avformat avutil swscale swresample)
if(OPTICMOS_WITH_DECKLINK)
    include(DeckLinkSDK)
endif()

add_subdirectory(src/core)
add_subdirectory(src/cli)
if(OPTICMOS_BUILD_APP)
    add_subdirectory(src/app)
endif()
if(OPTICMOS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# --- Packaging: `cmake --install` gives a self-contained folder, `cpack` a ZIP ---
if(WIN32)
    foreach(_comp avcodec avformat avutil swscale swresample)
        install(FILES "${FFmpeg_${_comp}_DLL}" DESTINATION bin)
    endforeach()
endif()
install(FILES LICENSE README.md THIRD_PARTY_NOTICES.md DESTINATION .)
if(FFMPEG_ROOT AND EXISTS "${FFMPEG_ROOT}/LICENSE")
    install(FILES "${FFMPEG_ROOT}/LICENSE" DESTINATION licenses RENAME FFmpeg-LICENSE.txt)
endif()
if(FFMPEG_ROOT AND EXISTS "${FFMPEG_ROOT}/README.txt")
    # Names the exact source commit and every library compiled into the DLLs.
    install(FILES "${FFMPEG_ROOT}/README.txt" DESTINATION licenses RENAME FFmpeg-BUILD-INFO.txt)
endif()
install(FILES licenses/LGPL-3.0.txt DESTINATION licenses RENAME Qt-LGPL-3.0.txt)
if(OPTICMOS_BUILD_APP AND Qt6_DIR)
    # Qt's own list of the third-party code inside its DLLs, with licenses.
    file(GLOB _qt_sbom "${Qt6_DIR}/../../../sbom/qt*.spdx")
    list(FILTER _qt_sbom EXCLUDE REGEX "\\.source\\.spdx$")
    install(FILES ${_qt_sbom} DESTINATION licenses)
endif()

set(CPACK_GENERATOR ZIP)
set(CPACK_PACKAGE_NAME Opticmos)
set(CPACK_PACKAGE_VENDOR "Opticmos contributors")
set(CPACK_PACKAGE_FILE_NAME "Opticmos-${PROJECT_VERSION}-windows-x64")
include(CPack)
