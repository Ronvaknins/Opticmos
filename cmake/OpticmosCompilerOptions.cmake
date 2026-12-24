# Shared compiler settings for every first-party target.

add_library(opticmos_options INTERFACE)
add_library(Opticmos::options ALIAS opticmos_options)

if(MSVC)
    target_compile_options(opticmos_options INTERFACE
        /W4 /permissive- /utf-8 /Zc:__cplusplus /Zc:preprocessor /MP
        /external:W0
        # C4251: dll-interface noise from Qt; C4127: constant conditional in templates
        /wd4251 /wd4127)
    target_compile_definitions(opticmos_options INTERFACE
        NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE
        _WIN32_WINNT=0x0A00 _CRT_SECURE_NO_WARNINGS)
    # Keep symbols for release builds so crash dumps are useful.
    target_compile_options(opticmos_options INTERFACE $<$<CONFIG:Release>:/Zi>)
    # PDBALTPATH stores only the PDB's file name in the .exe, not the build machine's path.
    target_link_options(opticmos_options INTERFACE
        $<$<CONFIG:Release>:/DEBUG /OPT:REF /OPT:ICF /PDBALTPATH:%_PDB%>)
else()
    target_compile_options(opticmos_options INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Copies the DLLs of imported shared libraries (FFmpeg) next to an executable.
function(opticmos_copy_runtime_dlls target)
    if(WIN32)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_RUNTIME_DLLS:${target}> $<TARGET_FILE_DIR:${target}>
            COMMAND_EXPAND_LISTS
            COMMENT "Copying runtime DLLs for ${target}")
    endif()
endfunction()
