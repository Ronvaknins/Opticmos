add_library(opticmos_core STATIC
    Channel.cpp
    Engine.cpp
    FfmpegUtil.cpp
    FileNaming.cpp
    FormatCatalog.cpp
    Log.cpp
    Media.cpp
    Platform.cpp
    Preview.cpp
    Recorder.cpp
    sources/DeckLinkDevices.cpp
    sources/SourceFactory.cpp
    sources/StreamSource.cpp
    sources/TestPatternSource.cpp
)

target_include_directories(opticmos_core PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(opticmos_core PUBLIC OPTICMOS_VERSION="${PROJECT_VERSION}")
target_link_libraries(opticmos_core
    PUBLIC FFmpeg::avcodec FFmpeg::avformat FFmpeg::avutil FFmpeg::swscale FFmpeg::swresample
    PRIVATE Opticmos::options)

if(WIN32)
    target_link_libraries(opticmos_core PUBLIC ole32 oleaut32 avrt winmm dbghelp powrprof)
endif()

if(OPTICMOS_WITH_DECKLINK)
    target_sources(opticmos_core PRIVATE sources/DeckLinkSource.cpp)
    target_compile_definitions(opticmos_core PUBLIC OPTICMOS_HAS_DECKLINK=1)
    target_link_libraries(opticmos_core PRIVATE decklink_sdk)
endif()
