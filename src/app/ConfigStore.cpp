#include "ConfigStore.h"

#include "core/FormatCatalog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

using namespace opticmos;

namespace configstore {

namespace {

QString s(const std::string& v) { return QString::fromStdString(v); }
std::string str(const QJsonObject& o, const char* key, const std::string& def) {
    return o.contains(QLatin1String(key)) ? o.value(QLatin1String(key)).toString().toStdString() : def;
}
int integer(const QJsonObject& o, const char* key, int def) { return o.value(QLatin1String(key)).toInt(def); }
double real(const QJsonObject& o, const char* key, double def) { return o.value(QLatin1String(key)).toDouble(def); }
bool boolean(const QJsonObject& o, const char* key, bool def) { return o.value(QLatin1String(key)).toBool(def); }

template <class E>
E enumFrom(const QJsonObject& o, const char* key, E def, std::initializer_list<E> values) {
    const std::string v = str(o, key, "");
    for (E e : values)
        if (v == toString(e)) return e;
    return def;
}

QString rateToString(Rational r) { return QStringLiteral("%1/%2").arg(r.num).arg(r.den); }
Rational rateFromString(const QString& v, Rational def) {
    const auto parts = v.split(QLatin1Char('/'));
    if (parts.size() != 2) return def;
    Rational r{parts[0].toInt(), parts[1].toInt()};
    return r.valid() ? r : def;
}

} // namespace

namespace {
QString g_configDir;
}

void setConfigDirectory(const QString& dir) { g_configDir = QDir(dir).absolutePath(); }

QString configDirectory() {
    return g_configDir.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) : g_configDir;
}

QString configPath() { return configDirectory() + QStringLiteral("/channels.json"); }

QString defaultOutputDirectory() {
    QString base = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (base.isEmpty()) base = QDir::homePath();
    return QDir::toNativeSeparators(base + QStringLiteral("/Opticmos"));
}

QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

QJsonObject toJson(const ChannelConfig& c) {
    const SourceConfig& src = c.source;
    QJsonObject source{
        {"type", toString(src.type)},
        {"deckLinkPersistentId", QString::number(src.deckLinkPersistentId, 16)},
        {"deckLinkIndex", src.deckLinkIndex},
        {"deckLinkMode", s(src.deckLinkMode)},
        {"tenBit", src.tenBit},
        {"url", s(src.url)},
        {"rtspTransport", s(src.rtspTransport)},
        {"hardwareDecode", src.hardwareDecode},
        {"timeoutMs", src.timeoutMs},
        {"reconnectDelayMs", src.reconnectDelayMs},
        {"width", src.width},
        {"height", src.height},
        {"frameRate", rateToString(src.frameRate)},
        {"interlaced", src.interlaced},
        {"audioChannels", src.audioChannels},
    };
    const VideoEncoderConfig& v = c.video;
    QJsonObject video{
        {"encoder", s(v.encoder)},  {"profile", s(v.profile)},       {"rateControl", toString(v.rateControl)},
        {"bitrateKbps", v.bitrateKbps}, {"maxBitrateKbps", v.maxBitrateKbps}, {"quality", v.quality},
        {"preset", s(v.preset)},    {"gopSeconds", v.gopSeconds},    {"bFrames", v.bFrames},
        {"tenBit", v.tenBit},
    };
    const AudioEncoderConfig& a = c.audio;
    QJsonObject audio{
        {"enabled", a.enabled}, {"encoder", s(a.encoder)}, {"channels", a.channels},
        {"layout", toString(a.layout)}, {"bitrateKbps", a.bitrateKbps},
    };
    const OutputConfig& o = c.output;
    QJsonObject output{
        {"container", s(o.container)}, {"directory", s(o.directory)}, {"filenameTemplate", s(o.filenameTemplate)},
        {"segmentMinutes", o.segmentMinutes}, {"fragmented", o.fragmented}, {"timecode", toString(o.timecode)},
    };
    return QJsonObject{
        {"id", s(c.id)}, {"name", s(c.name)}, {"autoStartInput", c.autoStartInput},
        {"source", source}, {"video", video}, {"audio", audio}, {"output", output},
    };
}

ChannelConfig fromJson(const QJsonObject& j) {
    ChannelConfig c;
    c.id = str(j, "id", newId().toStdString());
    c.name = str(j, "name", c.name);
    c.autoStartInput = boolean(j, "autoStartInput", c.autoStartInput);

    const QJsonObject src = j.value("source").toObject();
    SourceConfig& so = c.source;
    so.type = enumFrom(src, "type", so.type, {SourceType::TestPattern, SourceType::DeckLink, SourceType::Stream});
    so.deckLinkPersistentId = static_cast<int64_t>(src.value("deckLinkPersistentId").toString().toULongLong(nullptr, 16));
    so.deckLinkIndex = integer(src, "deckLinkIndex", so.deckLinkIndex);
    so.deckLinkMode = str(src, "deckLinkMode", so.deckLinkMode);
    so.tenBit = boolean(src, "tenBit", so.tenBit);
    so.url = str(src, "url", so.url);
    so.rtspTransport = str(src, "rtspTransport", so.rtspTransport);
    so.hardwareDecode = boolean(src, "hardwareDecode", so.hardwareDecode);
    so.timeoutMs = integer(src, "timeoutMs", so.timeoutMs);
    so.reconnectDelayMs = integer(src, "reconnectDelayMs", so.reconnectDelayMs);
    so.width = integer(src, "width", so.width);
    so.height = integer(src, "height", so.height);
    so.frameRate = rateFromString(src.value("frameRate").toString(), so.frameRate);
    so.interlaced = boolean(src, "interlaced", so.interlaced);
    so.audioChannels = integer(src, "audioChannels", so.audioChannels);

    const QJsonObject v = j.value("video").toObject();
    VideoEncoderConfig& vo = c.video;
    vo.encoder = str(v, "encoder", vo.encoder);
    vo.profile = str(v, "profile", vo.profile);
    vo.rateControl = enumFrom(v, "rateControl", vo.rateControl, {RateControl::VBR, RateControl::CBR, RateControl::ConstantQuality});
    vo.bitrateKbps = integer(v, "bitrateKbps", vo.bitrateKbps);
    vo.maxBitrateKbps = integer(v, "maxBitrateKbps", vo.maxBitrateKbps);
    vo.quality = integer(v, "quality", vo.quality);
    vo.preset = str(v, "preset", vo.preset);
    vo.gopSeconds = real(v, "gopSeconds", vo.gopSeconds);
    vo.bFrames = integer(v, "bFrames", vo.bFrames);
    vo.tenBit = boolean(v, "tenBit", vo.tenBit);

    const QJsonObject a = j.value("audio").toObject();
    AudioEncoderConfig& ao = c.audio;
    ao.enabled = boolean(a, "enabled", ao.enabled);
    ao.encoder = str(a, "encoder", ao.encoder);
    ao.channels = integer(a, "channels", ao.channels);
    ao.layout = enumFrom(a, "layout", ao.layout, {AudioTrackLayout::Multichannel, AudioTrackLayout::StereoPairs, AudioTrackLayout::Mono});
    ao.bitrateKbps = integer(a, "bitrateKbps", ao.bitrateKbps);

    const QJsonObject o = j.value("output").toObject();
    OutputConfig& oo = c.output;
    oo.container = str(o, "container", oo.container);
    oo.directory = str(o, "directory", defaultOutputDirectory().toStdString());
    oo.filenameTemplate = str(o, "filenameTemplate", oo.filenameTemplate);
    oo.segmentMinutes = integer(o, "segmentMinutes", oo.segmentMinutes);
    oo.fragmented = boolean(o, "fragmented", oo.fragmented);
    oo.timecode = enumFrom(o, "timecode", oo.timecode, {TimecodeSource::Embedded, TimecodeSource::TimeOfDay, TimecodeSource::Zero});
    return c;
}

std::vector<ChannelConfig> loadChannels(QString* error) {
    std::vector<ChannelConfig> out;
    QFile f(configPath());
    if (!f.exists()) return out;
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return out;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError) {
        if (error) *error = pe.errorString();
        return out;
    }
    for (const QJsonValue& v : doc.object().value("channels").toArray()) out.push_back(fromJson(v.toObject()));
    return out;
}

bool saveChannels(const std::vector<ChannelConfig>& channels, QString* error) {
    QDir().mkpath(QFileInfo(configPath()).absolutePath());
    QJsonArray arr;
    for (const auto& c : channels) arr.append(toJson(c));
    const QJsonObject root{{"version", 1}, {"channels", arr}};

    QSaveFile f(configPath());
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

ChannelConfig makeDefaultChannel(int number) {
    ChannelConfig c;
    c.id = newId().toStdString();
    c.name = QStringLiteral("Channel %1").arg(number).toStdString();
    c.source.type = SourceType::TestPattern;
    c.output.directory = defaultOutputDirectory().toStdString();
    c.output.container = "mov";
    c.audio.encoder = "pcm_s24le";
    // Prefer a working GPU encoder so a fresh setup is multi-channel friendly.
    c.video.encoder = "libx264";
    for (const char* enc : {"h264_nvenc", "h264_qsv", "h264_amf"}) {
        if (FormatCatalog::availability(enc) == Availability::Available) {
            c.video.encoder = enc;
            break;
        }
    }
    return c;
}

} // namespace configstore
