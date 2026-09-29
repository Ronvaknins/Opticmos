add_executable(opticmos_tests TestMain.cpp UnitTests.cpp RecordingTest.cpp)
target_link_libraries(opticmos_tests PRIVATE opticmos_core Opticmos::options)
opticmos_copy_runtime_dlls(opticmos_tests)

add_test(NAME unit COMMAND opticmos_tests unit)

# name | arguments. Hardware-encoder tests report "skipped" (exit 77) on
# machines without that GPU.
set(OPTICMOS_RECORDING_TESTS
    "x264_mp4_aac|vcodec=libx264 container=mp4 acodec=aac channels=2"
    "prores_hq_mov_pcm8|vcodec=prores_ks profile=3 container=mov acodec=pcm_s24le channels=8"
    "dnxhr_mxf_mono|vcodec=dnxhd profile=dnxhr_sq container=mxf acodec=pcm_s24le channels=4 layout=mono"
    "xdcam_1080i_mxf|vcodec=mpeg2video container=mxf acodec=pcm_s24le channels=4 layout=mono interlaced=1"
    "x264_1080i_ts|vcodec=libx264 container=ts acodec=aac channels=4 interlaced=1"
    "nvenc_h264_mov|vcodec=h264_nvenc container=mov acodec=pcm_s24le channels=2"
    "nvenc_hevc10_mkv|vcodec=hevc_nvenc tenbit=1 container=mkv acodec=aac channels=4 layout=pairs"
    "nvenc_av1_mp4|vcodec=av1_nvenc container=mp4 acodec=aac channels=2 fps=29.97"
    "qsv_h264_ts|vcodec=h264_qsv container=ts acodec=aac channels=2"
    "amf_hevc_mp4|vcodec=hevc_amf container=mp4 acodec=aac channels=2"
)
foreach(entry IN LISTS OPTICMOS_RECORDING_TESTS)
    string(REPLACE "|" ";" parts "${entry}")
    list(GET parts 0 name)
    list(GET parts 1 argstr)
    separate_arguments(args NATIVE_COMMAND "${argstr}")
    add_test(NAME record_${name} COMMAND opticmos_tests record ${args})
    set_tests_properties(record_${name} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60 LABELS recording)
endforeach()
