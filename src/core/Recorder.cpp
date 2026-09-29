#include "core/Recorder.h"

#include "core/FileNaming.h"
#include "core/FormatCatalog.h"
#include "core/Log.h"
#include "core/Platform.h"

extern "C" {
#include <libavutil/audio_fifo.h>
#include <libavutil/timecode.h>
}

#include <chrono>
#include <cmath>
#include <ctime>

namespace opticmos {

namespace {

constexpr int kAudioRate = 48000;
constexpr int64_t kMaxWriteQueueBytes = 256LL << 20;  // encoded data waiting for the disk
constexpr int64_t kInputBudgetBytes = 768LL << 20;    // raw video waiting for the encoder
constexpr double kMaxGapFillSeconds = 10.0;
constexpr int64_t kAudioResyncSamples = kAudioRate / 10;  // tolerate 100 ms of jitter
constexpr int64_t kMaxSilenceSamples = kAudioRate * 10;

struct AudioFifoFree {
    void operator()(AVAudioFifo* f) const { av_audio_fifo_free(f); }
};

AVRational sampleAspectFor(const VideoFormat& f) {
    // Rec.601 SD rasters are non-square.
    if (f.width == 720 && f.height == 576) return AVRational{16, 15};
    if (f.width == 720 && (f.height == 480 || f.height == 486)) return AVRational{8, 9};
    return AVRational{1, 1};
}

void applyColor(AVCodecContext* ctx, AVColorSpace cs) {
    ctx->color_range = AVCOL_RANGE_MPEG;
    ctx->colorspace = cs;
    switch (cs) {
    case AVCOL_SPC_SMPTE170M:
    case AVCOL_SPC_BT470BG:
        ctx->color_primaries = cs == AVCOL_SPC_BT470BG ? AVCOL_PRI_BT470BG : AVCOL_PRI_SMPTE170M;
        ctx->color_trc = AVCOL_TRC_BT709;
        break;
    case AVCOL_SPC_BT2020_NCL:
        ctx->color_primaries = AVCOL_PRI_BT2020;
        ctx->color_trc = AVCOL_TRC_BT709;
        break;
    default:
        ctx->colorspace = AVCOL_SPC_BT709;
        ctx->color_primaries = AVCOL_PRI_BT709;
        ctx->color_trc = AVCOL_TRC_BT709;
        break;
    }
}

} // namespace

const char* toString(RecorderState s) {
    switch (s) {
    case RecorderState::WaitingForVideo: return "Waiting for video";
    case RecorderState::Recording: return "Recording";
    case RecorderState::Finalizing: return "Finalizing";
    case RecorderState::Finished: return "Finished";
    case RecorderState::Failed: return "Failed";
    }
    return "";
}

struct Recorder::OutputFile {
    AVFormatContext* oc = nullptr;
    std::filesystem::path path;
    bool headerWritten = false;
    bool failed = false;

    ~OutputFile() {
        if (!oc) return;
        if (oc->pb) avio_closep(&oc->pb);
        avformat_free_context(oc);
    }
};

struct Recorder::WriteCommand {
    std::shared_ptr<OutputFile> file;
    PacketPtr packet;  // nullptr: finalize the file
    int64_t bytes = 0;
};

namespace {

struct AudioTrack {
    CodecContextPtr enc;
    AVStream* st = nullptr;
    int firstChannel = 0;
    int channels = 0;
    int frameSize = 1024;
    int64_t nextPts = 0;
    std::unique_ptr<AVAudioFifo, AudioFifoFree> fifo;
    std::vector<uint8_t> packed;
    std::vector<std::vector<float>> planar;
};

} // namespace

struct Recorder::Segment {
    std::shared_ptr<OutputFile> file;
    VideoFormat inFormat;
    Rational rate;
    TimeUs t0 = 0;
    int64_t nextIndex = 0;  // timeline slot of the next video frame
    int64_t maxFrames = 0;  // rollover threshold, 0 = unlimited

    CodecContextPtr venc;
    AVStream* vst = nullptr;
    AVPixelFormat encFormat = AV_PIX_FMT_NONE;
    SwsPtr sws;
    AVPixelFormat swsSrc = AV_PIX_FMT_NONE;
    bool swsFields = false;
    PictureBufferPool pool;
    FramePtr last;

    std::vector<std::unique_ptr<AudioTrack>> tracks;
    bool audioStarted = false;
    int64_t audioSamples = 0;
    std::vector<int32_t> silence;

    PacketPtr pkt = makePacket();
};

Recorder::Recorder(ChannelConfig config)
    : config_(std::move(config)), input_(2048), writeQueue_(1'000'000) {}

Recorder::~Recorder() {
    requestStop();
    if (encodeThread_.joinable()) encodeThread_.join();
    if (writeThread_.joinable()) writeThread_.join();
}

void Recorder::start() {
    if (started_.exchange(true)) return;
    platform::acquireKeepAwake();
    writeThread_ = std::thread([this] { writeLoop(); });
    encodeThread_ = std::thread([this] { encodeLoop(); });
}

void Recorder::pushVideo(const VideoFramePtr& f) {
    if (!started_ || stopRequested_ || failed_ || !f || !f->frame) return;
    if (maxQueuedVideo_ == 0) {
        const int bytes = std::max(1, av_image_get_buffer_size(f->format.pixelFormat, f->format.width, f->format.height, 1));
        const int bySeconds = static_cast<int>(std::ceil(f->format.frameRate.toDouble() * 2.0));
        maxQueuedVideo_ = std::clamp(static_cast<int>(std::min<int64_t>(kInputBudgetBytes / bytes, bySeconds)), 8, 240);
    }
    if (queuedVideo_ >= maxQueuedVideo_) {
        if (framesDropped_++ % 50 == 0)
            logWarn("recorder", "[{}] Encoder cannot keep up, dropping frames ({} so far)", config_.name,
                    framesDropped_.load());
        return;
    }
    ++queuedVideo_;
    if (!input_.tryPush(f)) {
        --queuedVideo_;
        ++framesDropped_;
    }
}

void Recorder::pushAudio(const AudioFramePtr& a) {
    if (!started_ || stopRequested_ || failed_ || !a || !a->frame) return;
    input_.tryPush(a);
}

void Recorder::requestStop() {
    if (stopRequested_.exchange(true)) return;
    input_.close();
    if (!started_) finished_ = true;
}

bool Recorder::finished() const { return finished_; }

void Recorder::waitFinished() {
    if (encodeThread_.joinable()) encodeThread_.join();
}

RecorderStats Recorder::stats() const {
    RecorderStats s;
    s.state = state_;
    s.framesWritten = framesWritten_;
    s.framesDropped = framesDropped_;
    s.framesDuplicated = framesDuplicated_;
    s.framesSkipped = framesSkipped_;
    s.bytesWritten = bytesWrittenClosed_ + bytesWrittenCurrent_;
    s.durationSec = static_cast<double>(durationUsClosed_ + segmentDurationUs_) / 1e6;
    s.averageBitrateKbps = s.durationSec > 0.5 ? static_cast<double>(s.bytesWritten) * 8.0 / s.durationSec / 1000.0 : 0.0;
    s.queuedFrames = queuedVideo_;
    s.queueCapacity = maxQueuedVideo_;
    std::lock_guard lock(infoMutex_);
    s.segment = static_cast<int>(files_.size());
    s.currentFile = currentFile_;
    s.startTimecode = startTimecode_;
    s.videoDescription = videoDescription_;
    s.error = error_;
    return s;
}

std::vector<std::filesystem::path> Recorder::files() const {
    std::lock_guard lock(infoMutex_);
    return files_;
}

void Recorder::fail(const std::string& message) {
    bool expected = false;
    if (!failed_.compare_exchange_strong(expected, true)) return;
    {
        std::lock_guard lock(infoMutex_);
        error_ = message;
    }
    state_ = RecorderState::Failed;
    logError("recorder", "[{}] {}", config_.name, message);
}

// ---------------------------------------------------------------------------
// Threads

void Recorder::encodeLoop() {
    platform::configureCurrentThread("opticmos-encode", platform::ThreadRole::Encode);
    while (true) {
        auto item = input_.pop(std::chrono::milliseconds(100));
        if (!item) {
            if (stopRequested_) break;
            continue;
        }
        if (auto* v = std::get_if<VideoFramePtr>(&*item)) {
            --queuedVideo_;
            if (!failed_) handleVideo(**v);
        } else if (auto* a = std::get_if<AudioFramePtr>(&*item)) {
            if (!failed_) handleAudio(**a);
        }
    }

    if (!failed_) state_ = RecorderState::Finalizing;
    finishSegment();
    writeQueue_.close();
    if (writeThread_.joinable()) writeThread_.join();

    swr_.reset();
    if (!swrOut_.empty()) av_freep(&swrOut_[0]);
    if (!failed_) state_ = RecorderState::Finished;
    platform::releaseKeepAwake();
    logInfo("recorder", "[{}] Recording finished: {} frames, {} dropped, {} repeated, {:.1f} MB", config_.name,
            framesWritten_.load(), framesDropped_.load(), framesDuplicated_.load(),
            static_cast<double>(bytesWrittenClosed_.load()) / 1e6);
    finished_ = true;
}

void Recorder::writeLoop() {
    platform::configureCurrentThread("opticmos-write", platform::ThreadRole::Write);
    while (true) {
        auto cmd = writeQueue_.pop(std::chrono::milliseconds(200));
        if (!cmd) {
            if (writeQueue_.closed()) break;
            continue;
        }
        WriteCommand& c = **cmd;
        queuedWriteBytes_ -= c.bytes;
        OutputFile& f = *c.file;

        if (c.packet) {
            if (f.failed) continue;
            int ret = av_interleaved_write_frame(f.oc, c.packet.get());
            if (ret < 0) {
                f.failed = true;
                fail(std::format("Write error on {}: {}", pathUtf8(f.path.filename()), averror(ret)));
                continue;
            }
            bytesWrittenCurrent_ = avio_tell(f.oc->pb);
            continue;
        }

        // Finalize.
        if (f.headerWritten) {
            int ret = av_write_trailer(f.oc);
            if (ret < 0) logError("recorder", "[{}] Finalizing {} failed: {}", config_.name, pathUtf8(f.path), averror(ret));
        }
        const int64_t size = f.oc->pb ? avio_size(f.oc->pb) : 0;
        if (f.oc->pb) avio_closep(&f.oc->pb);
        bytesWrittenClosed_ += std::max<int64_t>(size, 0);
        bytesWrittenCurrent_ = 0;
        logInfo("recorder", "[{}] Closed {} ({:.1f} MB)", config_.name, pathUtf8(f.path), static_cast<double>(size) / 1e6);
    }
}

// ---------------------------------------------------------------------------
// Video

void Recorder::handleVideo(const VideoFrame& in) {
    if (!in.frame || !in.format.valid()) return;

    if (segment_) {
        const VideoFormat& cur = segment_->inFormat;
        if (in.format.width != cur.width || in.format.height != cur.height || !(in.format.frameRate == cur.frameRate) ||
            in.format.fieldOrder != cur.fieldOrder) {
            logWarn("recorder", "[{}] Input changed from {} to {}; continuing in a new file", config_.name,
                    cur.shortName(), in.format.shortName());
            finishSegment();
        } else if (segment_->maxFrames > 0 && segment_->nextIndex >= segment_->maxFrames) {
            finishSegment();  // Scheduled segment rollover.
        }
    }
    if (!segment_ && !openSegment(in)) return;
    Segment& seg = *segment_;

    // Slot on the constant-frame-rate timeline.
    const int64_t idx = av_rescale_rnd(in.pts - seg.t0, seg.rate.num, static_cast<int64_t>(seg.rate.den) * 1000000,
                                       AV_ROUND_NEAR_INF);
    if (idx < seg.nextIndex) {
        ++framesSkipped_;
        return;
    }
    if (idx > seg.nextIndex) {
        const int64_t gap = idx - seg.nextIndex;
        const auto maxFill = static_cast<int64_t>(kMaxGapFillSeconds * seg.rate.toDouble());
        if (gap <= maxFill && seg.last) {
            logDebug("recorder", "[{}] {} frame gap in input at {:.2f} s, repeating the last frame", config_.name, gap,
                     static_cast<double>(seg.nextIndex) * seg.rate.den / seg.rate.num);
            for (int64_t i = 0; i < gap && !failed_; ++i) {
                FramePtr dup(av_frame_clone(seg.last.get()));
                if (!dup) break;
                dup->pts = seg.nextIndex++;
                encodeVideo(seg, dup.get());
                ++framesDuplicated_;
            }
        } else {
            logWarn("recorder", "[{}] {} frame gap in input; timeline jumps", config_.name, gap);
            seg.nextIndex = idx;
        }
    }

    FramePtr conv;
    if (!convertVideo(seg, in, conv)) {
        fail("Video conversion failed");
        return;
    }
    conv->pts = seg.nextIndex++;
    encodeVideo(seg, conv.get());
    seg.last = std::move(conv);
    segmentDurationUs_ = av_rescale(seg.nextIndex, 1000000LL * seg.rate.den, seg.rate.num);
}

bool Recorder::convertVideo(Segment& seg, const VideoFrame& in, FramePtr& out) {
    const AVFrame* src = in.frame.get();
    const auto srcFmt = static_cast<AVPixelFormat>(src->format);
    const int w = src->width;
    const int h = src->height;

    if (srcFmt == seg.encFormat) {
        out.reset(av_frame_clone(src));  // zero copy
    } else {
        out = seg.pool.allocate(seg.encFormat, w, h);
        if (!out) return false;

        // Changing vertical chroma resolution (4:2:2 -> 4:2:0) on interlaced
        // content must be done per field or the fields' colours bleed together.
        const AVPixFmtDescriptor* sd = av_pix_fmt_desc_get(srcFmt);
        const AVPixFmtDescriptor* dd = av_pix_fmt_desc_get(seg.encFormat);
        const bool fields = seg.inFormat.interlaced() && sd && dd && sd->log2_chroma_h != dd->log2_chroma_h && h % 4 == 0;

        if (!seg.sws || seg.swsSrc != srcFmt || seg.swsFields != fields) {
            const int sh = fields ? h / 2 : h;
            seg.sws.reset(sws_getContext(w, sh, srcFmt, w, sh, seg.encFormat, SWS_BILINEAR, nullptr, nullptr, nullptr));
            if (!seg.sws) return false;
            const int* coeffs = sws_getCoefficients(seg.inFormat.colorSpace == AVCOL_SPC_BT709 ? SWS_CS_ITU709
                                                                                                : SWS_CS_DEFAULT);
            sws_setColorspaceDetails(seg.sws.get(), coeffs, 0, coeffs, 0, 0, 1 << 16, 1 << 16);
            seg.swsSrc = srcFmt;
            seg.swsFields = fields;
        }

        if (!fields) {
            sws_scale(seg.sws.get(), src->data, src->linesize, 0, h, out->data, out->linesize);
        } else {
            for (int field = 0; field < 2; ++field) {
                const uint8_t* sp[4] = {};
                int sl[4] = {};
                uint8_t* dp[4] = {};
                int dl[4] = {};
                for (int p = 0; p < 4; ++p) {
                    if (src->data[p]) {
                        sp[p] = src->data[p] + field * src->linesize[p];
                        sl[p] = src->linesize[p] * 2;
                    }
                    if (out->data[p]) {
                        dp[p] = out->data[p] + field * out->linesize[p];
                        dl[p] = out->linesize[p] * 2;
                    }
                }
                sws_scale(seg.sws.get(), sp, sl, 0, h / 2, dp, dl);
            }
        }
    }

    out->color_range = AVCOL_RANGE_MPEG;
    out->colorspace = seg.venc->colorspace;
    out->color_primaries = seg.venc->color_primaries;
    out->color_trc = seg.venc->color_trc;
    out->flags &= ~(AV_FRAME_FLAG_INTERLACED | AV_FRAME_FLAG_TOP_FIELD_FIRST);
    if (seg.inFormat.interlaced()) {
        out->flags |= AV_FRAME_FLAG_INTERLACED;
        if (seg.inFormat.fieldOrder == FieldOrder::TopFieldFirst) out->flags |= AV_FRAME_FLAG_TOP_FIELD_FIRST;
    }
    return true;
}

void Recorder::encodeVideo(Segment& seg, AVFrame* frame) {
    int ret = avcodec_send_frame(seg.venc.get(), frame);
    if (ret < 0 && ret != AVERROR_EOF) {
        fail("Video encoder error: " + averror(ret));
        return;
    }
    while ((ret = avcodec_receive_packet(seg.venc.get(), seg.pkt.get())) >= 0) {
        if (seg.pkt->duration <= 0) seg.pkt->duration = 1;
        sendPacket(seg, seg.pkt.get(), seg.venc.get(), seg.vst);
    }
    if (ret != AVERROR(EAGAIN) && ret != AVERROR_EOF) fail("Video encoder error: " + averror(ret));
    if (frame) ++framesWritten_;
}

void Recorder::sendPacket(Segment& seg, AVPacket* pkt, AVCodecContext* enc, AVStream* st) {
    av_packet_rescale_ts(pkt, enc->time_base, st->time_base);
    pkt->stream_index = st->index;

    auto cmd = std::make_unique<WriteCommand>();
    cmd->file = seg.file;
    cmd->packet = makePacket();
    av_packet_move_ref(cmd->packet.get(), pkt);
    cmd->bytes = cmd->packet->size;

    // Back-pressure: if storage stalls, slow the encoder (the input queue then
    // absorbs the stall, and only overflows into counted frame drops).
    while (queuedWriteBytes_ > kMaxWriteQueueBytes && !failed_)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    queuedWriteBytes_ += cmd->bytes;
    writeQueue_.push(std::move(cmd));
}

bool Recorder::openVideoEncoder(Segment& seg, const VideoFormat& in) {
    const VideoCodecInfo* vi = FormatCatalog::findVideo(config_.video.encoder);
    const AVCodec* codec = vi ? avcodec_find_encoder_by_name(vi->encoder.c_str()) : nullptr;
    if (!codec) {
        fail("Video encoder '" + config_.video.encoder + "' is not available");
        return false;
    }
    const VideoEncoderConfig& vc = config_.video;
    const double fps = in.frameRate.toDouble();
    const bool ten = vc.tenBit && vi->supportsTenBit;
    const std::string preset = vc.preset.empty() ? vi->defaultPreset : vc.preset;
    const std::string profile = vc.profile.empty() ? vi->defaultProfile : vc.profile;
    const int64_t bitrate = static_cast<int64_t>(vc.bitrateKbps) * 1000;
    const int64_t maxrate = vc.maxBitrateKbps > 0 ? static_cast<int64_t>(vc.maxBitrateKbps) * 1000
                            : vc.rateControl == RateControl::CBR ? bitrate
                                                                 : bitrate * 3 / 2;

    CodecContextPtr ctx(avcodec_alloc_context3(codec));
    ctx->width = in.width;
    ctx->height = in.height;
    ctx->pix_fmt = seg.encFormat = FormatCatalog::encoderPixelFormat(*vi, vc);
    ctx->time_base = AVRational{in.frameRate.den, in.frameRate.num};
    ctx->framerate = in.frameRate.toAV();
    ctx->sample_aspect_ratio = sampleAspectFor(in);
    applyColor(ctx.get(), in.colorSpace);
    ctx->field_order = in.fieldOrder == FieldOrder::TopFieldFirst      ? AV_FIELD_TT
                       : in.fieldOrder == FieldOrder::BottomFieldFirst ? AV_FIELD_BB
                                                                       : AV_FIELD_PROGRESSIVE;
    ctx->gop_size = std::max(1, static_cast<int>(std::lround(vc.gopSeconds * fps)));
    if (vc.bFrames >= 0) ctx->max_b_frames = vc.bFrames;
    if (seg.file->oc->oformat->flags & AVFMT_GLOBALHEADER) ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    AvDict opts;
    auto setBitrate = [&] {
        ctx->bit_rate = bitrate;
        ctx->rc_max_rate = maxrate;
        ctx->rc_buffer_size = static_cast<int>(std::min<int64_t>(vc.rateControl == RateControl::CBR ? bitrate : maxrate * 2, INT32_MAX));
    };

    switch (vi->vendor) {
    case EncoderVendor::Nvidia:
        opts.set("preset", preset);
        opts.set("tune", "hq");
        opts.set("spatial-aq", 1);
        opts.set("forced-idr", 1);
        opts.set("strict_gop", 1);
        if (vi->codecId == AV_CODEC_ID_H264) opts.set("profile", "high");
        if (vi->codecId == AV_CODEC_ID_HEVC) opts.set("profile", ten ? "main10" : "main");
        if (vc.rateControl == RateControl::ConstantQuality) {
            opts.set("rc", "vbr");
            opts.set("cq", vc.quality);
            ctx->bit_rate = 0;
        } else {
            opts.set("rc", vc.rateControl == RateControl::CBR ? "cbr" : "vbr");
            setBitrate();
        }
        break;
    case EncoderVendor::Intel:
        opts.set("preset", preset);
        opts.set("async_depth", 4);
        if (vc.rateControl == RateControl::ConstantQuality) ctx->global_quality = vc.quality;
        else setBitrate();
        break;
    case EncoderVendor::Amd:
        opts.set("usage", "transcoding");
        opts.set("quality", preset);
        if (vc.rateControl == RateControl::ConstantQuality) {
            opts.set("rc", "cqp");
            opts.set("qp_i", vc.quality);
            opts.set("qp_p", vc.quality);
            opts.set("qp_b", vc.quality);
        } else {
            opts.set("rc", vc.rateControl == RateControl::CBR ? "cbr" : "vbr_peak");
            setBitrate();
        }
        break;
    case EncoderVendor::Software:
        ctx->thread_count = 0;
        switch (vi->codecId) {
        case AV_CODEC_ID_H264:
        case AV_CODEC_ID_HEVC:
            opts.set("preset", preset);
            if (vc.rateControl == RateControl::ConstantQuality) opts.set("crf", vc.quality);
            else setBitrate();
            if (vi->codecId == AV_CODEC_ID_H264) {
                if (vc.rateControl == RateControl::CBR) opts.set("x264-params", "nal-hrd=cbr");
                if (in.interlaced()) ctx->flags |= AV_CODEC_FLAG_INTERLACED_DCT | AV_CODEC_FLAG_INTERLACED_ME;
            } else {
                opts.set("x265-params", "log-level=error");
            }
            break;
        case AV_CODEC_ID_PRORES:
            opts.set("profile", profile);
            opts.set("vendor", "apl0");
            break;
        case AV_CODEC_ID_DNXHD:
            opts.set("profile", profile);
            if (in.interlaced()) ctx->flags |= AV_CODEC_FLAG_INTERLACED_DCT;
            break;
        case AV_CODEC_ID_MPEG2VIDEO: {
            // Sony XDCAM HD422: 4:2:2 long-GOP MPEG-2 at a constant 50 Mb/s.
            const bool hd1080 = in.width == 1920 && in.height == 1080;
            const bool hd720 = in.width == 1280 && in.height == 720;
            if (!hd1080 && !hd720) {
                fail("XDCAM HD422 needs a 1080 or 720 line input, got " + in.shortName());
                return false;
            }
            ctx->bit_rate = ctx->rc_min_rate = ctx->rc_max_rate = 50'000'000;
            ctx->rc_buffer_size = 17'825'792;
            ctx->rc_initial_buffer_occupancy = 17'825'792;
            ctx->gop_size = std::lround(fps) % 25 == 0 ? 12 : 15;
            ctx->max_b_frames = 2;
            ctx->qmin = 1;
            ctx->qmax = 12;
            ctx->profile = 0;  // 4:2:2 profile
            ctx->level = 2;    // high level
            opts.set("intra_vlc", 1);
            opts.set("non_linear_quant", 1);
            opts.set("dc", 10);
            opts.set("lmin", 118);  // 1 * FF_QP2LAMBDA
            opts.set("mpv_flags", "+strict_gop");
            opts.set("sc_threshold", 1000000000);
            if (in.interlaced()) ctx->flags |= AV_CODEC_FLAG_INTERLACED_DCT | AV_CODEC_FLAG_INTERLACED_ME;
            break;
        }
        default: break;
        }
        break;
    }

    int ret = avcodec_open2(ctx.get(), codec, opts.ptr());
    if (ret < 0) {
        std::string hint;
        if (vi->vendor == EncoderVendor::Nvidia) hint = " (GPU unavailable or NVENC session limit reached)";
        fail(std::format("Cannot start {} for {}: {}{}", vi->label, in.shortName(), averror(ret), hint));
        return false;
    }
    if (const std::string unused = opts.unusedKeys(); !unused.empty())
        logDebug("recorder", "[{}] {} ignored options: {}", config_.name, vi->encoder, unused);

    seg.vst = avformat_new_stream(seg.file->oc, nullptr);
    avcodec_parameters_from_context(seg.vst->codecpar, ctx.get());
    seg.vst->time_base = ctx->time_base;
    seg.vst->avg_frame_rate = ctx->framerate;
    seg.vst->sample_aspect_ratio = ctx->sample_aspect_ratio;
    // Apple players and NLEs only accept HEVC tagged as hvc1.
    if (vi->codecId == AV_CODEC_ID_HEVC && (config_.output.container == "mov" || config_.output.container == "mp4"))
        seg.vst->codecpar->codec_tag = MKTAG('h', 'v', 'c', '1');
    seg.venc = std::move(ctx);

    std::string rate;
    if (vi->usesBitrate)
        rate = vc.rateControl == RateControl::ConstantQuality ? std::format(" CQ {}", vc.quality)
                                                              : std::format(" {:g} Mb/s", vc.bitrateKbps / 1000.0);
    std::string prof;
    for (const auto& p : vi->profiles)
        if (p.value == profile) prof = " " + p.label;
    std::lock_guard lock(infoMutex_);
    videoDescription_ = std::format("{} -> {}{}{}", in.shortName(), prof.empty() ? vi->label : prof.substr(1), rate,
                                    ten ? " 10-bit" : "");
    return true;
}

// ---------------------------------------------------------------------------
// Audio

bool Recorder::openAudioTracks(Segment& seg) {
    const AudioCodecInfo* ai = FormatCatalog::findAudio(config_.audio.encoder);
    const AVCodec* codec = ai ? avcodec_find_encoder_by_name(ai->encoder.c_str()) : nullptr;
    if (!codec) {
        fail("Audio encoder '" + config_.audio.encoder + "' is not available");
        return false;
    }

    const int total = std::clamp(config_.audio.channels, 1, 16);
    AudioTrackLayout layout = config_.audio.layout;
    if (layout == AudioTrackLayout::Multichannel && total > ai->maxChannelsPerTrack) layout = AudioTrackLayout::StereoPairs;

    std::vector<std::pair<int, int>> ranges;
    if (layout == AudioTrackLayout::Multichannel) ranges.emplace_back(0, total);
    else if (layout == AudioTrackLayout::StereoPairs)
        for (int c = 0; c < total; c += 2) ranges.emplace_back(c, std::min(2, total - c));
    else
        for (int c = 0; c < total; ++c) ranges.emplace_back(c, 1);

    for (auto [first, count] : ranges) {
        auto t = std::make_unique<AudioTrack>();
        t->firstChannel = first;
        t->channels = count;
        CodecContextPtr ctx(avcodec_alloc_context3(codec));
        ctx->sample_rate = kAudioRate;
        av_channel_layout_default(&ctx->ch_layout, count);
        ctx->sample_fmt = ai->codecId == AV_CODEC_ID_PCM_S16LE   ? AV_SAMPLE_FMT_S16
                          : ai->codecId == AV_CODEC_ID_PCM_S24LE ? AV_SAMPLE_FMT_S32
                                                                 : AV_SAMPLE_FMT_FLTP;
        if (ai->codecId == AV_CODEC_ID_PCM_S24LE) ctx->bits_per_raw_sample = 24;
        ctx->time_base = AVRational{1, kAudioRate};
        if (ai->compressed) ctx->bit_rate = static_cast<int64_t>(config_.audio.bitrateKbps) * 1000;
        if (seg.file->oc->oformat->flags & AVFMT_GLOBALHEADER) ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

        int ret = avcodec_open2(ctx.get(), codec, nullptr);
        if (ret < 0) {
            fail(std::format("Cannot start {} audio ({} ch): {}", ai->label, count, averror(ret)));
            return false;
        }
        t->frameSize = ctx->frame_size > 0 ? ctx->frame_size : 1024;
        t->fifo.reset(av_audio_fifo_alloc(ctx->sample_fmt, count, t->frameSize * 4));
        t->st = avformat_new_stream(seg.file->oc, nullptr);
        avcodec_parameters_from_context(t->st->codecpar, ctx.get());
        t->st->time_base = ctx->time_base;
        t->enc = std::move(ctx);
        seg.tracks.push_back(std::move(t));
    }
    return true;
}

void Recorder::handleAudio(const AudioFrame& in) {
    if (!segment_ || segment_->tracks.empty()) return;
    Segment& seg = *segment_;
    const AVFrame* f = in.frame.get();
    if (!in.format.valid() || f->nb_samples <= 0) return;

    // Stage 1: whatever the source delivers -> 32-bit planar at 48 kHz.
    if (!swr_ || !(swrIn_ == in.format)) {
        SwrContext* s = nullptr;
        AVChannelLayout layout{};
        av_channel_layout_copy(&layout, &f->ch_layout);
        if (layout.nb_channels != in.format.channels) av_channel_layout_default(&layout, in.format.channels);
        int ret = swr_alloc_set_opts2(&s, &layout, AV_SAMPLE_FMT_S32P, kAudioRate, &layout, in.format.sampleFormat,
                                      in.format.sampleRate, 0, nullptr);
        av_channel_layout_uninit(&layout);
        if (ret < 0 || swr_init(s) < 0) {
            swr_free(&s);
            fail("Unsupported audio format from source");
            return;
        }
        swr_.reset(s);
        swrIn_ = in.format;
        if (!swrOut_.empty()) av_freep(&swrOut_[0]);
        swrOut_.assign(static_cast<size_t>(in.format.channels), nullptr);
        swrOutCapacity_ = 0;
    }
    const int cap = swr_get_out_samples(swr_.get(), f->nb_samples);
    if (cap > swrOutCapacity_) {
        if (!swrOut_.empty() && swrOut_[0]) av_freep(&swrOut_[0]);
        if (av_samples_alloc(swrOut_.data(), nullptr, in.format.channels, cap, AV_SAMPLE_FMT_S32P, 0) < 0) {
            fail("Out of memory (audio)");
            return;
        }
        swrOutCapacity_ = cap;
    }
    const int n = swr_convert(swr_.get(), swrOut_.data(), cap, const_cast<const uint8_t**>(f->extended_data), f->nb_samples);
    if (n <= 0) return;

    // Place on the segment timeline; absorb jitter, fix real gaps and overlaps.
    const int64_t pos = av_rescale(in.pts - seg.t0, kAudioRate, 1000000);
    int64_t skip = 0;
    int64_t pad = 0;
    if (!seg.audioStarted) {
        seg.audioStarted = true;
        if (pos > 0) pad = pos;
        else skip = -pos;
    } else {
        const int64_t drift = pos - seg.audioSamples;
        if (drift > kAudioResyncSamples) pad = drift;
        else if (drift < -kAudioResyncSamples) skip = -drift;
    }
    if (pad > 0) {
        pad = std::min(pad, kMaxSilenceSamples);
        seg.silence.assign(static_cast<size_t>(kAudioRate / 10), 0);
        std::vector<const int32_t*> zero(16, seg.silence.data());
        while (pad > 0) {
            const int chunk = static_cast<int>(std::min<int64_t>(pad, kAudioRate / 10));
            writeAudio(seg, zero, chunk);
            pad -= chunk;
        }
    }
    if (skip >= n) return;

    std::vector<const int32_t*> planes(swrOut_.size());
    for (size_t c = 0; c < planes.size(); ++c) planes[c] = reinterpret_cast<const int32_t*>(swrOut_[c]) + skip;
    writeAudio(seg, planes, n - static_cast<int>(skip));
}

void Recorder::writeAudio(Segment& seg, const std::vector<const int32_t*>& planes, int samples) {
    for (size_t i = 0; i < seg.tracks.size(); ++i) {
        AudioTrack& t = *seg.tracks[i];
        auto source = [&](int c) -> const int32_t* {
            const int ch = t.firstChannel + c;
            return ch < static_cast<int>(planes.size()) ? planes[ch] : nullptr;  // missing channel => silence
        };
        void* data[16] = {};
        switch (t.enc->sample_fmt) {
        case AV_SAMPLE_FMT_S32: {
            t.packed.resize(static_cast<size_t>(samples) * t.channels * 4);
            auto* d = reinterpret_cast<int32_t*>(t.packed.data());
            for (int c = 0; c < t.channels; ++c) {
                const int32_t* s = source(c);
                for (int k = 0; k < samples; ++k) d[k * t.channels + c] = s ? s[k] : 0;
            }
            data[0] = d;
            break;
        }
        case AV_SAMPLE_FMT_S16: {
            t.packed.resize(static_cast<size_t>(samples) * t.channels * 2);
            auto* d = reinterpret_cast<int16_t*>(t.packed.data());
            for (int c = 0; c < t.channels; ++c) {
                const int32_t* s = source(c);
                for (int k = 0; k < samples; ++k) d[k * t.channels + c] = s ? static_cast<int16_t>(s[k] >> 16) : 0;
            }
            data[0] = d;
            break;
        }
        default: {  // FLTP
            t.planar.resize(static_cast<size_t>(t.channels));
            for (int c = 0; c < t.channels; ++c) {
                t.planar[c].resize(static_cast<size_t>(samples));
                const int32_t* s = source(c);
                for (int k = 0; k < samples; ++k) t.planar[c][k] = s ? static_cast<float>(s[k]) / 2147483648.0f : 0.0f;
                data[c] = t.planar[c].data();
            }
            break;
        }
        }
        if (av_audio_fifo_write(t.fifo.get(), data, samples) < samples) {
            fail("Out of memory (audio fifo)");
            return;
        }
        encodeAudioTrack(seg, i, false);
    }
    seg.audioSamples += samples;
}

void Recorder::encodeAudioTrack(Segment& seg, size_t index, bool flush) {
    AudioTrack& t = *seg.tracks[index];
    AVCodecContext* enc = t.enc.get();
    FramePtr frame = makeFrame();
    int ret = 0;

    auto drain = [&] {
        while ((ret = avcodec_receive_packet(enc, seg.pkt.get())) >= 0) sendPacket(seg, seg.pkt.get(), enc, t.st);
        if (ret != AVERROR(EAGAIN) && ret != AVERROR_EOF) fail("Audio encoder error: " + averror(ret));
    };

    while (!failed_) {
        const int available = av_audio_fifo_size(t.fifo.get());
        if (available <= 0 || (available < t.frameSize && !flush)) break;
        const int n = std::min(available, t.frameSize);
        frame->nb_samples = n;
        frame->format = enc->sample_fmt;
        frame->sample_rate = enc->sample_rate;
        av_channel_layout_copy(&frame->ch_layout, &enc->ch_layout);
        if (av_frame_get_buffer(frame.get(), 0) < 0) {
            fail("Out of memory (audio frame)");
            return;
        }
        av_audio_fifo_read(t.fifo.get(), reinterpret_cast<void**>(frame->extended_data), n);
        frame->pts = t.nextPts;
        t.nextPts += n;
        ret = avcodec_send_frame(enc, frame.get());
        av_frame_unref(frame.get());
        if (ret < 0) {
            fail("Audio encoder error: " + averror(ret));
            return;
        }
        drain();
    }
    if (flush && !failed_) {
        avcodec_send_frame(enc, nullptr);
        drain();
    }
}

// ---------------------------------------------------------------------------
// Segments

std::string Recorder::chooseTimecode(const VideoFrame& first, Rational rate) const {
    std::string tc;
    const TimecodeSource src = config_.output.timecode;
    if (src == TimecodeSource::Embedded && !first.timecode.empty()) tc = first.timecode;
    if (tc.empty() && src != TimecodeSource::Zero) {
        const auto now = std::chrono::system_clock::now();
        const std::time_t t = std::chrono::system_clock::to_time_t(now);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
        const double secs = tm.tm_hour * 3600.0 + tm.tm_min * 60.0 + tm.tm_sec + static_cast<double>(ms) / 1000.0;
        tc = makeTimecode(rate, std::llround(secs * rate.toDouble()), isDropFrameRate(rate));
    }
    if (tc.empty()) tc = isDropFrameRate(rate) ? "00:00:00;00" : "00:00:00:00";

    AVTimecode check{};
    if (av_timecode_init_from_string(&check, rate.toAV(), tc.c_str(), nullptr) < 0) return {};
    return tc;
}

bool Recorder::openSegment(const VideoFrame& first) {
    const ContainerInfo* ci = FormatCatalog::findContainer(config_.output.container);
    if (!ci || !FormatCatalog::findVideo(config_.video.encoder)) {
        fail("Invalid recording configuration");
        return false;
    }

    auto seg = std::make_unique<Segment>();
    seg->inFormat = first.format;
    seg->rate = first.format.frameRate;
    seg->t0 = first.pts;
    if (config_.output.segmentMinutes > 0)
        seg->maxFrames = std::llround(config_.output.segmentMinutes * 60.0 * seg->rate.toDouble());

    const std::filesystem::path dir = utf8Path(config_.output.directory);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const int segmentNumber = static_cast<int>(files().size()) + 1;
    auto file = std::make_shared<OutputFile>();
    file->path = makeUniqueOutputPath(dir, config_.output.filenameTemplate, config_.name, segmentNumber,
                                      std::chrono::system_clock::now(), ci->extension);
    const std::string pathStr = pathUtf8(file->path);

    int ret = avformat_alloc_output_context2(&file->oc, nullptr, ci->muxer.c_str(), pathStr.c_str());
    if (ret < 0 || !file->oc) {
        fail("Cannot create " + ci->label + " muxer: " + averror(ret));
        return false;
    }
    seg->file = file;
    if (!openVideoEncoder(*seg, first.format)) return false;
    if (config_.audio.enabled && !openAudioTracks(*seg)) return false;

    const std::string tc = chooseTimecode(first, seg->rate);
    if (!tc.empty()) {
        av_dict_set(&seg->vst->metadata, "timecode", tc.c_str(), 0);
        av_dict_set(&file->oc->metadata, "timecode", tc.c_str(), 0);
    }
    av_dict_set(&file->oc->metadata, "creation_time", "now", 0);
    av_dict_set(&file->oc->metadata, "title", config_.name.c_str(), 0);
    av_dict_set(&file->oc->metadata, "comment", "Recorded with Opticmos " OPTICMOS_VERSION, 0);

    ret = avio_open2(&file->oc->pb, pathStr.c_str(), AVIO_FLAG_WRITE, nullptr, nullptr);
    if (ret < 0) {
        fail(std::format("Cannot create {}: {}", pathStr, averror(ret)));
        return false;
    }

    AvDict muxOpts;
    if (ci->supportsFragmented && config_.output.fragmented) {
        // Fragments are self-contained: the file stays playable if power is lost
        // and can be opened by NLEs while it is still growing.
        muxOpts.set("movflags", "+frag_keyframe+empty_moov+default_base_moof");
        muxOpts.set("min_frag_duration", 1000000);
    }
    ret = avformat_write_header(file->oc, muxOpts.ptr());
    if (ret < 0) {
        fail(std::format("Cannot start {} file: {}", ci->label, averror(ret)));
        avio_closep(&file->oc->pb);
        std::filesystem::remove(file->path, ec);
        return false;
    }
    file->headerWritten = true;

    {
        std::lock_guard lock(infoMutex_);
        currentFile_ = pathStr;
        if (files_.empty()) startTimecode_ = tc;
        files_.push_back(file->path);
    }
    logInfo("recorder", "[{}] Recording {} to {} (timecode {}, {} audio track(s))", config_.name, videoDescription_,
            pathStr, tc.empty() ? "none" : tc, seg->tracks.size());
    segment_ = std::move(seg);
    segmentDurationUs_ = 0;
    state_ = RecorderState::Recording;
    return true;
}

void Recorder::finishSegment() {
    if (!segment_) return;
    Segment& seg = *segment_;
    if (!failed_ && seg.venc) {
        encodeVideo(seg, nullptr);
        for (size_t i = 0; i < seg.tracks.size(); ++i) encodeAudioTrack(seg, i, true);
    }
    auto cmd = std::make_unique<WriteCommand>();
    cmd->file = seg.file;
    writeQueue_.push(std::move(cmd));

    durationUsClosed_ += segmentDurationUs_.exchange(0);
    segment_.reset();
}

} // namespace opticmos
