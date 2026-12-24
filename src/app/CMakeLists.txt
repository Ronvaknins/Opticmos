find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets OpenGL OpenGLWidgets Svg)
qt_standard_project_setup()

qt_add_executable(opticmos WIN32
    main.cpp
    AudioMeter.cpp AudioMeter.h
    ChannelDialog.cpp ChannelDialog.h
    ChannelTile.cpp ChannelTile.h
    ConfigStore.cpp ConfigStore.h
    LogPanel.cpp LogPanel.h
    MainWindow.cpp MainWindow.h
    PreviewWidget.cpp PreviewWidget.h
    Theme.cpp Theme.h
    TransportBar.cpp TransportBar.h
    VtrKey.cpp VtrKey.h
    resources/opticmos.rc
)

qt_add_resources(opticmos "opticmos_resources"
    PREFIX "/"
    BASE resources
    FILES
        resources/icons/folder.svg
        resources/icons/logo.svg
        resources/icons/power.svg
        resources/icons/record.svg
        resources/icons/settings.svg
        resources/icons/stop.svg
        resources/icons/trash.svg
)

set_target_properties(opticmos PROPERTIES OUTPUT_NAME Opticmos)
target_link_libraries(opticmos PRIVATE
    opticmos_core Opticmos::options
    Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets Qt6::Svg)

opticmos_copy_runtime_dlls(opticmos)

# Make the build tree runnable: copy the Qt runtime next to the executable.
if(WIN32)
    get_target_property(_qmake_path Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin_dir "${_qmake_path}" DIRECTORY)
    add_custom_command(TARGET opticmos POST_BUILD
        COMMAND "${_qt_bin_dir}/windeployqt.exe" --no-translations --no-system-d3d-compiler
                --no-opengl-sw --no-quick-import --verbose 0 "$<TARGET_FILE:opticmos>"
        COMMENT "Deploying Qt runtime for Opticmos")
endif()

install(TARGETS opticmos RUNTIME DESTINATION bin)
# The installed folder is what gets published, so it must not contain Microsoft's
# runtime DLLs: the GPL only treats them as system libraries while they are *not*
# shipped with the program. Users install the Visual C++ runtime themselves.
qt_generate_deploy_app_script(TARGET opticmos OUTPUT_SCRIPT _deploy_script
    NO_TRANSLATIONS
    NO_COMPILER_RUNTIME
    DEPLOY_TOOL_OPTIONS --no-system-d3d-compiler --no-system-dxc-compiler --no-opengl-sw)
install(SCRIPT "${_deploy_script}")
