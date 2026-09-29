# Compiles the vendored DeckLink SDK IDL with MIDL into a C header plus the
# interface-ID definitions, exposed as the `decklink_sdk` static library.

set(DECKLINK_IDL_DIR "${PROJECT_SOURCE_DIR}/third_party/decklink-sdk/win")
set(DECKLINK_GEN_DIR "${PROJECT_BINARY_DIR}/generated/decklink")
file(GLOB DECKLINK_IDL_FILES CONFIGURE_DEPENDS "${DECKLINK_IDL_DIR}/*.idl")

find_program(MIDL_EXECUTABLE midl REQUIRED
    DOC "Microsoft IDL compiler (ships with the Windows SDK)")

add_custom_command(
    OUTPUT "${DECKLINK_GEN_DIR}/DeckLinkAPI_h.h" "${DECKLINK_GEN_DIR}/DeckLinkAPI_i.c"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${DECKLINK_GEN_DIR}"
    # MIDL runs cl.exe from PATH as its preprocessor (it cannot take a
    # /cpp_cmd path containing spaces), so builds must run in a VS dev shell.
    COMMAND ${MIDL_EXECUTABLE} /nologo /env x64 /W1 /char signed
            /I "${DECKLINK_IDL_DIR}"
            /out "${DECKLINK_GEN_DIR}"
            /h DeckLinkAPI_h.h /iid DeckLinkAPI_i.c
            /tlb DeckLinkAPI.tlb /proxy DeckLinkAPI_p.c /dlldata dlldata.c
            "${DECKLINK_IDL_DIR}/DeckLinkAPI.idl"
    DEPENDS ${DECKLINK_IDL_FILES}
    WORKING_DIRECTORY "${DECKLINK_IDL_DIR}"
    COMMENT "MIDL: generating DeckLink API bindings"
    VERBATIM)

add_library(decklink_sdk STATIC "${DECKLINK_GEN_DIR}/DeckLinkAPI_i.c")
target_include_directories(decklink_sdk SYSTEM PUBLIC "${DECKLINK_GEN_DIR}" "${DECKLINK_IDL_DIR}")
target_link_libraries(decklink_sdk PUBLIC ole32 oleaut32)
