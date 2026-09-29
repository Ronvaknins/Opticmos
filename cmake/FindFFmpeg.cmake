#[=======================================================================[.rst:
FindFFmpeg
----------

Locates a shared FFmpeg build (headers, import libraries and DLLs) and
creates ``FFmpeg::<component>`` imported targets.

Search hints: the ``FFMPEG_ROOT`` CMake or environment variable, which points
at a directory containing ``include/``, ``lib/`` and ``bin/`` (the layout of
the Gyan / BtbN Windows "shared" builds). Falls back to pkg-config on
non-Windows platforms.
#]=======================================================================]

include(FindPackageHandleStandardArgs)

set(_ffmpeg_hints ${FFMPEG_ROOT} $ENV{FFMPEG_ROOT})
if(NOT FFmpeg_FIND_COMPONENTS)
    set(FFmpeg_FIND_COMPONENTS avcodec avformat avutil swscale swresample)
endif()

find_package(PkgConfig QUIET)

foreach(_comp IN LISTS FFmpeg_FIND_COMPONENTS)
    string(TOUPPER ${_comp} _COMP)

    if(PKG_CONFIG_FOUND AND NOT _ffmpeg_hints)
        pkg_check_modules(PC_FFMPEG_${_COMP} QUIET lib${_comp})
    endif()

    find_path(FFmpeg_${_comp}_INCLUDE_DIR
        NAMES lib${_comp}/${_comp}.h lib${_comp}/version.h
        HINTS ${_ffmpeg_hints} ${PC_FFMPEG_${_COMP}_INCLUDE_DIRS}
        PATH_SUFFIXES include)

    find_library(FFmpeg_${_comp}_LIBRARY
        NAMES ${_comp} lib${_comp}
        HINTS ${_ffmpeg_hints} ${PC_FFMPEG_${_COMP}_LIBRARY_DIRS}
        PATH_SUFFIXES lib)

    if(WIN32)
        file(GLOB _dll LIST_DIRECTORIES false "${_ffmpeg_hints}/bin/${_comp}-*.dll")
        list(GET _dll 0 _dll)
        set(FFmpeg_${_comp}_DLL "${_dll}" CACHE FILEPATH "FFmpeg ${_comp} DLL")
    endif()

    if(FFmpeg_${_comp}_INCLUDE_DIR AND FFmpeg_${_comp}_LIBRARY)
        set(FFmpeg_${_comp}_FOUND TRUE)
        if(NOT TARGET FFmpeg::${_comp})
            if(WIN32 AND FFmpeg_${_comp}_DLL)
                add_library(FFmpeg::${_comp} SHARED IMPORTED)
                set_target_properties(FFmpeg::${_comp} PROPERTIES
                    IMPORTED_LOCATION "${FFmpeg_${_comp}_DLL}"
                    IMPORTED_IMPLIB "${FFmpeg_${_comp}_LIBRARY}")
            else()
                add_library(FFmpeg::${_comp} UNKNOWN IMPORTED)
                set_target_properties(FFmpeg::${_comp} PROPERTIES
                    IMPORTED_LOCATION "${FFmpeg_${_comp}_LIBRARY}")
            endif()
            set_target_properties(FFmpeg::${_comp} PROPERTIES
                INTERFACE_INCLUDE_DIRECTORIES "${FFmpeg_${_comp}_INCLUDE_DIR}")
        endif()
        list(APPEND FFmpeg_INCLUDE_DIRS ${FFmpeg_${_comp}_INCLUDE_DIR})
        list(APPEND FFmpeg_LIBRARIES FFmpeg::${_comp})
    endif()
endforeach()

if(FFmpeg_avutil_INCLUDE_DIR AND EXISTS "${FFmpeg_avutil_INCLUDE_DIR}/libavutil/ffversion.h")
    file(STRINGS "${FFmpeg_avutil_INCLUDE_DIR}/libavutil/ffversion.h" _ver REGEX "FFMPEG_VERSION")
    string(REGEX REPLACE ".*\"n?([^\"]+)\".*" "\\1" FFmpeg_VERSION "${_ver}")
endif()

list(REMOVE_DUPLICATES FFmpeg_INCLUDE_DIRS)
find_package_handle_standard_args(FFmpeg
    REQUIRED_VARS FFmpeg_INCLUDE_DIRS
    VERSION_VAR FFmpeg_VERSION
    HANDLE_COMPONENTS)
