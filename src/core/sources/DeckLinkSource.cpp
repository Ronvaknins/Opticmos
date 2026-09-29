#include "core/sources/DeckLinkSource.h"

#include "core/Log.h"
#include "core/sources/DeckLinkCommon.h"
#include "core/sources/DeckLinkDevices.h"

#include <cstring>

namespace opticmos {

using namespace decklink;

namespace {

BMDPixelFormat captureFormatFor(bool tenBit, bool rgb) {
    if (rgb) return bmdFormat8BitBGRA;
    return tenBit ? bmdFormat10BitYUV : bmdFormat8BitYUV;
}

} // namespace

struct DeckLinkSource::Impl final : public IDeckLinkInputCallback {
    explicit Impl(const SourceConfig& c) : config(c) {}

    // --- IUnknown (lifetime is owned by DeckLinkSource; refcount only guards the driver) ---
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(iid, IID_IUnknown) || IsEqualIID(iid, IID_IDeckLinkInputCallback)) {
            *ppv = static_cast<IDeckLinkInputCallback*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }

    HRESULT STDMETHODCALLTYPE VideoInputFormatChanged(BMDVideoInputFormatChangedEvents events,
                                                      IDeckLinkDisplayMode* mode,
                                                      BMDDetectedVideoInputFormatFlags flags) override;
    HRESULT STDMETHODCALLTYPE VideoInputFrameArrived(IDeckLinkVideoInputFrame* video,
                                                     IDeckLinkAudioInputPacket* audio) override;

    bool open();
    void close();
    void setFormat(IDeckLinkDisplayMode* mode);
    FramePtr convertVideo(IDeckLinkVideoInputFrame* video);
    std::string readTimecode(IDeckLinkVideoInputFrame* video);

    SourceConfig config;
    SourceSink* sink = nullptr;
    std::atomic<ULONG> refs{1};

    ComPtr<IDeckLink> device;
    ComPtr<IDeckLinkInput> input;
    std::string deviceName = "DeckLink";
    bool formatDetection = false;
    int audioChannels = 2;
    bool streaming = false;

    std::mutex formatMutex;
    VideoFormat format;

    // Callback-thread state.
    bool threadConfigured = false;
    bool haveSignal = true;
    PictureBufferPool pool;
    CodecContextPtr v210;
    PacketPtr v210Packet;
    FramePtr v210Frame;
};

bool DeckLinkSource::Impl::open() {
    ComPtr<IDeckLinkIterator> it = createIterator();
    if (!it) {
        sink->onSourceState(SourceState::Error, "Blackmagic Desktop Video driver not installed");
        return false;
    }

    // Prefer the persistent id so channel mapping survives slot changes.
    ComPtr<IDeckLink> candidate;
    int index = 0;
    while (it->Next(candidate.ReleaseAndGetAddressOf()) == S_OK) {
        ComPtr<IDeckLinkProfileAttributes> attrs;
        LONGLONG pid = 0;
        if (SUCCEEDED(candidate.As(&attrs))) attrs->GetInt(BMDDeckLinkPersistentID, &pid);
        const bool match = config.deckLinkPersistentId != 0 ? pid == config.deckLinkPersistentId
                                                            : index == config.deckLinkIndex;
        if (match) {
            device = candidate;
            break;
        }
        ++index;
    }
    if (!device) {
        sink->onSourceState(SourceState::Error, "DeckLink device not found");
        logError("decklink", "Configured DeckLink device (index {}, id {:x}) not found", config.deckLinkIndex,
                 config.deckLinkPersistentId);
        return false;
    }

    BSTR bname = nullptr;
    if (SUCCEEDED(device->GetDisplayName(&bname))) deviceName = takeBstr(bname);
    if (FAILED(device.As(&input))) {
        sink->onSourceState(SourceState::Error, deviceName + " has no capture input");
        return false;
    }

    ComPtr<IDeckLinkProfileAttributes> attrs;
    LONGLONG maxAudio = 2;
    if (SUCCEEDED(device.As(&attrs))) {
        BOOL flag = FALSE;
        if (SUCCEEDED(attrs->GetFlag(BMDDeckLinkSupportsInputFormatDetection, &flag))) formatDetection = flag;
        attrs->GetInt(BMDDeckLinkMaximumAudioChannels, &maxAudio);
    }

    const bool autoMode = config.deckLinkMode.empty() || config.deckLinkMode == "auto";
    auto mode = static_cast<BMDDisplayMode>(autoMode ? static_cast<uint32_t>(bmdModeHD1080i50)
                                                     : stringToFourcc(config.deckLinkMode));
    if (autoMode && !formatDetection)
        logWarn("decklink", "{} cannot auto-detect the input format; assuming 1080i50", deviceName);

    const auto flags = static_cast<BMDVideoInputFlags>(autoMode && formatDetection ? bmdVideoInputEnableFormatDetection
                                                                                   : bmdVideoInputFlagDefault);
    HRESULT hr = input->EnableVideoInput(mode, captureFormatFor(config.tenBit, false), flags);
    if (FAILED(hr)) {
        const std::string msg = hr == E_ACCESSDENIED ? "input is in use by another application"
                                                     : "video mode not supported by this input";
        sink->onSourceState(SourceState::Error, deviceName + ": " + msg);
        logError("decklink", "EnableVideoInput({}) failed on {}: {} (0x{:08x})", fourccToString(mode), deviceName, msg,
                 static_cast<uint32_t>(hr));
        return false;
    }

    // SDI embeds audio in groups; the driver accepts 2, 8 or 16 channels.
    const int requested = config.audioChannels <= 2 ? 2 : config.audioChannels <= 8 ? 8 : 16;
    audioChannels = std::min<int>(requested, static_cast<int>(std::max<LONGLONG>(2, maxAudio)));
    if (FAILED(input->EnableAudioInput(bmdAudioSampleRate48kHz, bmdAudioSampleType32bitInteger,
                                       static_cast<unsigned>(audioChannels)))) {
        logWarn("decklink", "{}: could not enable {} audio channels, capturing video only", deviceName, audioChannels);
        audioChannels = 0;
    }

    ComPtr<IDeckLinkDisplayMode> dm;
    if (SUCCEEDED(input->GetDisplayMode(mode, &dm))) setFormat(dm.Get());

    input->SetCallback(this);
    if (FAILED(input->StartStreams())) {
        sink->onSourceState(SourceState::Error, deviceName + ": failed to start capture");
        input->SetCallback(nullptr);
        input->DisableVideoInput();
        input->DisableAudioInput();
        return false;
    }
    streaming = true;
    logInfo("decklink", "Capturing from {} ({}, {}-bit, {} audio channels{})", deviceName, format.shortName(),
            config.tenBit ? 10 : 8, audioChannels, formatDetection && autoMode ? ", auto-detect" : "");
    sink->onSourceState(SourceState::Starting, deviceName + ": waiting for signal");
    return true;
}

void DeckLinkSource::Impl::close() {
    if (input && streaming) {
        input->StopStreams();
        input->SetCallback(nullptr);
        input->DisableVideoInput();
        input->DisableAudioInput();
        streaming = false;
        logInfo("decklink", "Stopped capture on {}", deviceName);
    }
    input.Reset();
    device.Reset();
}

void DeckLinkSource::Impl::setFormat(IDeckLinkDisplayMode* mode) {
    VideoFormat f;
    f.width = static_cast<int>(mode->GetWidth());
    f.height = static_cast<int>(mode->GetHeight());
    f.frameRate = frameRateOf(mode);
    f.fieldOrder = fieldOrderOf(mode);
    const BMDDisplayModeFlags mf = mode->GetFlags();
    f.colorSpace = (mf & bmdDisplayModeColorspaceRec2020) ? AVCOL_SPC_BT2020_NCL
                   : (mf & bmdDisplayModeColorspaceRec601) ? AVCOL_SPC_SMPTE170M
                                                           : AVCOL_SPC_BT709;
    std::lock_guard lock(formatMutex);
    f.pixelFormat = format.pixelFormat;
    format = f;
}

HRESULT DeckLinkSource::Impl::VideoInputFormatChanged(BMDVideoInputFormatChangedEvents events,
                                                      IDeckLinkDisplayMode* mode,
                                                      BMDDetectedVideoInputFormatFlags flags) {
    if (!mode || !input) return S_OK;
    const bool rgb = (flags & bmdDetectedVideoInputRGB444) != 0;
    const BMDPixelFormat pf = captureFormatFor(config.tenBit, rgb);

    input->PauseStreams();
    HRESULT hr = input->EnableVideoInput(mode->GetDisplayMode(), pf, bmdVideoInputEnableFormatDetection);
    input->FlushStreams();
    input->StartStreams();

    setFormat(mode);
    BSTR name = nullptr;
    std::string modeName = SUCCEEDED(mode->GetName(&name)) ? takeBstr(name) : fourccToString(mode->GetDisplayMode());
    logInfo("decklink", "{}: input changed to {} ({}{}), events 0x{:x}", deviceName, modeName, rgb ? "RGB" : "YUV",
            (flags & bmdDetectedVideoInput10BitDepth) ? " 10-bit" : "", static_cast<unsigned>(events));
    if (FAILED(hr)) sink->onSourceState(SourceState::Error, "Unsupported input format " + modeName);
    return S_OK;
}

std::string DeckLinkSource::Impl::readTimecode(IDeckLinkVideoInputFrame* video) {
    for (BMDTimecodeFormat tf : {bmdTimecodeRP188Any, bmdTimecodeVITC}) {
        ComPtr<IDeckLinkTimecode> tc;
        if (video->GetTimecode(tf, &tc) == S_OK && tc) {
            BSTR s = nullptr;
            if (SUCCEEDED(tc->GetString(&s))) return takeBstr(s);
        }
    }
    return {};
}

FramePtr DeckLinkSource::Impl::convertVideo(IDeckLinkVideoInputFrame* video) {
    const int w = static_cast<int>(video->GetWidth());
    const int h = static_cast<int>(video->GetHeight());
    const long rowBytes = video->GetRowBytes();
    void* bytes = nullptr;
    if (FAILED(video->GetBytes(&bytes)) || !bytes) return nullptr;
    const auto* src = static_cast<const uint8_t*>(bytes);

    switch (video->GetPixelFormat()) {
    case bmdFormat8BitYUV:
    case bmdFormat8BitBGRA: {
        const AVPixelFormat pf = video->GetPixelFormat() == bmdFormat8BitYUV ? AV_PIX_FMT_UYVY422 : AV_PIX_FMT_BGRA;
        FramePtr f = pool.allocate(pf, w, h);
        if (!f) return nullptr;
        av_image_copy_plane(f->data[0], f->linesize[0], src, static_cast<int>(rowBytes), w * (pf == AV_PIX_FMT_BGRA ? 4 : 2), h);
        return f;
    }
    case bmdFormat10BitYUV: {
        // Unpack v210 with FFmpeg's SIMD decoder into planar 4:2:2 10-bit.
        if (!v210 || v210->width != w || v210->height != h) {
            const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_V210);
            v210.reset(avcodec_alloc_context3(codec));
            v210->width = w;
            v210->height = h;
            v210->thread_count = 4;
            v210->thread_type = FF_THREAD_SLICE;
            av_opt_set_int(v210->priv_data, "custom_stride", rowBytes, 0);
            if (avcodec_open2(v210.get(), codec, nullptr) < 0) {
                v210.reset();
                return nullptr;
            }
            v210Packet = makePacket();
            v210Frame = makeFrame();
        }
        const int size = static_cast<int>(rowBytes) * h;
        av_packet_unref(v210Packet.get());
        if (av_new_packet(v210Packet.get(), size) < 0) return nullptr;
        std::memcpy(v210Packet->data, src, static_cast<size_t>(size));
        if (avcodec_send_packet(v210.get(), v210Packet.get()) < 0) return nullptr;
        if (avcodec_receive_frame(v210.get(), v210Frame.get()) < 0) return nullptr;
        FramePtr f(av_frame_clone(v210Frame.get()));
        av_frame_unref(v210Frame.get());
        return f;
    }
    default:
        return nullptr;
    }
}

HRESULT DeckLinkSource::Impl::VideoInputFrameArrived(IDeckLinkVideoInputFrame* video, IDeckLinkAudioInputPacket* audio) {
    if (!threadConfigured) {
        platform::configureCurrentThread("opticmos-decklink", platform::ThreadRole::Capture);
        threadConfigured = true;
    }

    if (video) {
        const bool noSignal = (video->GetFlags() & bmdFrameHasNoInputSource) != 0;
        if (noSignal != !haveSignal) {
            haveSignal = !noSignal;
            if (noSignal) sink->onSourceState(SourceState::NoSignal, deviceName + ": no input signal");
            else sink->onSourceState(SourceState::Running, deviceName);
        }

        BMDTimeValue t = 0, dur = 0;
        video->GetStreamTime(&t, &dur, 1000000);
        FramePtr frame = convertVideo(video);
        if (frame) {
            auto vf = std::make_shared<VideoFrame>();
            {
                std::lock_guard lock(formatMutex);
                vf->format = format;
            }
            vf->format.width = frame->width;
            vf->format.height = frame->height;
            vf->format.pixelFormat = static_cast<AVPixelFormat>(frame->format);
            frame->color_range = AVCOL_RANGE_MPEG;
            frame->colorspace = vf->format.colorSpace;
            vf->frame = std::move(frame);
            vf->pts = t;
            vf->noSignal = noSignal;
            if (!noSignal) vf->timecode = readTimecode(video);
            sink->onVideoFrame(std::move(vf));
        }
    }

    if (audio && audioChannels > 0) {
        const long samples = audio->GetSampleFrameCount();
        void* bytes = nullptr;
        BMDTimeValue t = 0;
        if (samples > 0 && SUCCEEDED(audio->GetBytes(&bytes)) && bytes && SUCCEEDED(audio->GetPacketTime(&t, 1000000))) {
            auto af = std::make_shared<AudioFrame>();
            af->frame = makeFrame();
            AVFrame* f = af->frame.get();
            f->format = AV_SAMPLE_FMT_S32;
            f->sample_rate = 48000;
            f->nb_samples = static_cast<int>(samples);
            av_channel_layout_default(&f->ch_layout, audioChannels);
            if (av_frame_get_buffer(f, 0) >= 0) {
                std::memcpy(f->data[0], bytes, static_cast<size_t>(samples) * audioChannels * sizeof(int32_t));
                af->format = AudioFormat{48000, audioChannels, AV_SAMPLE_FMT_S32};
                af->pts = t;
                sink->onAudioFrame(std::move(af));
            }
        }
    }
    return S_OK;
}

DeckLinkSource::DeckLinkSource(const SourceConfig& config) : impl_(std::make_unique<Impl>(config)) {}

DeckLinkSource::~DeckLinkSource() { stop(); }

std::string DeckLinkSource::description() const {
    return impl_->deviceName + (impl_->config.deckLinkMode == "auto" ? " (auto)" : " (" + impl_->config.deckLinkMode + ")");
}

bool DeckLinkSource::start(SourceSink* sink) {
    stop();
    impl_->sink = sink;
    impl_->haveSignal = true;
    return impl_->open();
}

void DeckLinkSource::stop() {
    const bool wasStreaming = impl_->streaming;
    impl_->close();  // StopStreams() waits for in-flight callbacks.
    if (wasStreaming && impl_->sink) impl_->sink->onSourceState(SourceState::Stopped, {});
    impl_->sink = nullptr;
}

} // namespace opticmos
