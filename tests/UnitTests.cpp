#include "TestSupport.h"

#include "core/BoundedQueue.h"
#include "core/FileNaming.h"
#include "core/FormatCatalog.h"
#include "core/Media.h"

#include <chrono>
#include <fstream>

using namespace opticmos;

namespace {

void testFileNaming() {
    // 2026-03-04 05:06:07 local time
    std::tm tm{};
    tm.tm_year = 126;
    tm.tm_mon = 2;
    tm.tm_mday = 4;
    tm.tm_hour = 5;
    tm.tm_min = 6;
    tm.tm_sec = 7;
    tm.tm_isdst = -1;
    const auto when = std::chrono::system_clock::from_time_t(std::mktime(&tm));

    CHECK_EQ(expandFilenameTemplate("{channel}_{date}_{time}", "CAM 1", 1, when), std::string("CAM 1_2026-03-04_05-06-07"));
    CHECK_EQ(expandFilenameTemplate("{yyyy}{MM}{dd}-{HH}{mm}{ss}-{seg}", "x", 12, when), std::string("20260304-050607-012"));
    CHECK_EQ(expandFilenameTemplate("{unknown}", "x", 1, when), std::string("{unknown}"));
    CHECK_EQ(sanitizeFileName("a<b>c:d\"e/f\\g|h?i*j"), std::string("a_b_c_d_e_f_g_h_i_j"));
    CHECK_EQ(sanitizeFileName("name. . "), std::string("name"));
    CHECK_EQ(sanitizeFileName(""), std::string("recording"));

    const auto dir = std::filesystem::temp_directory_path() / "opticmos-unit";
    std::filesystem::create_directories(dir);
    const auto first = makeUniqueOutputPath(dir, "clip", "x", 1, when, ".mov");
    CHECK_EQ(first.filename().string(), std::string("clip.mov"));
    std::ofstream(first).put('x');
    const auto second = makeUniqueOutputPath(dir, "clip", "x", 1, when, ".mov");
    CHECK_EQ(second.filename().string(), std::string("clip_2.mov"));
    const auto seg2 = makeUniqueOutputPath(dir, "clip", "x", 2, when, ".mov");
    CHECK_EQ(seg2.filename().string(), std::string("clip_002.mov"));
    std::filesystem::remove_all(dir);
}

void testTimecode() {
    CHECK_EQ(makeTimecode({25, 1}, 0, false), std::string("00:00:00:00"));
    CHECK_EQ(makeTimecode({25, 1}, 90000, false), std::string("01:00:00:00"));
    CHECK_EQ(makeTimecode({30000, 1001}, 1800, true), std::string("00:01:00;02"));
    CHECK(isDropFrameRate({30000, 1001}));
    CHECK(!isDropFrameRate({25, 1}));
}

void testVideoFormat() {
    VideoFormat f;
    f.width = 1920;
    f.height = 1080;
    f.pixelFormat = AV_PIX_FMT_UYVY422;
    f.frameRate = {25, 1};
    f.fieldOrder = FieldOrder::TopFieldFirst;
    CHECK_EQ(f.shortName(), std::string("1920x1080i50"));
    f.fieldOrder = FieldOrder::Progressive;
    f.frameRate = {30000, 1001};
    CHECK_EQ(f.shortName(), std::string("1920x1080p29.97"));
    CHECK_EQ(f.frameDurationUs(), int64_t(33366));
}

void testQueue() {
    BoundedQueue<int> q(2);
    CHECK(q.tryPush(1));
    CHECK(q.tryPush(2));
    CHECK(!q.tryPush(3));
    CHECK_EQ(q.pop(std::chrono::milliseconds(1)).value_or(-1), 1);
    q.close();
    CHECK(!q.tryPush(4));
    CHECK_EQ(q.pop(std::chrono::milliseconds(1)).value_or(-1), 2);  // drains after close
    CHECK(!q.pop(std::chrono::milliseconds(1)).has_value());
}

void testCatalog() {
    auto c = [](const char* k) { return *FormatCatalog::findContainer(k); };
    auto v = [](const char* k) { return *FormatCatalog::findVideo(k); };
    auto a = [](const char* k) { return *FormatCatalog::findAudio(k); };
    CHECK(FormatCatalog::compatible(c("mov"), v("prores_ks")));
    CHECK(!FormatCatalog::compatible(c("mp4"), v("prores_ks")));
    CHECK(FormatCatalog::compatible(c("mxf"), v("mpeg2video")));
    CHECK(FormatCatalog::compatible(c("mp4"), v("hevc_nvenc")));
    CHECK(!FormatCatalog::compatible(c("mxf"), a("aac")));
    CHECK(!FormatCatalog::compatible(c("ts"), a("pcm_s24le")));
    CHECK(FormatCatalog::compatible(c("mov"), a("pcm_s24le")));

    VideoEncoderConfig cfg;
    cfg.profile = "4";
    CHECK_EQ(FormatCatalog::encoderPixelFormat(v("prores_ks"), cfg), AV_PIX_FMT_YUV444P10LE);
    cfg.profile = "dnxhr_sq";
    CHECK_EQ(FormatCatalog::encoderPixelFormat(v("dnxhd"), cfg), AV_PIX_FMT_YUV422P);
    cfg.tenBit = true;
    CHECK_EQ(FormatCatalog::encoderPixelFormat(v("hevc_nvenc"), cfg), AV_PIX_FMT_P010LE);
    CHECK_EQ(FormatCatalog::encoderPixelFormat(v("h264_nvenc"), cfg), AV_PIX_FMT_YUV420P);  // no 10-bit H.264
}

} // namespace

int runUnitTests() {
    testFileNaming();
    testTimecode();
    testVideoFormat();
    testQueue();
    testCatalog();
    if (test::failures()) std::fprintf(stderr, "%d check(s) failed\n", test::failures());
    else std::fprintf(stderr, "All unit tests passed\n");
    return test::failures() ? 1 : 0;
}
