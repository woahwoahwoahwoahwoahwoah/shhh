#include "Formats.h"
#include "core/audio/Listen.h"
#include "core/audio/Reading.h"
#include "core/audio/Transcription.h"

#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <tuple>

namespace YouTube {

namespace {
constexpr int kSharpest = 720, kSharpEnough = 360, kSmaller = 480;
constexpr qint64 kLarge = 600LL * 1000 * 1000;

struct Format {
    Part part;
    QString sound;
    int width = 0, height = 0, channels = 0, language = 0, preference = 0;
    double fps = 0, rate = 0;
    bool seen = false, heard = false, plain = false, drc = false, sdr = true;

    int across() const { return width > 0 && height > 0 ? std::min(width, height) : std::max(width, height); }
};

bool named(const QString& codec) { return !codec.isEmpty() && codec != QLatin1String("none") && codec != QLatin1String("unknown"); }

QVector<Format> formatsOf(const QJsonObject& info, double seconds) {
    QVector<Format> out;
    for (const QJsonValue& v : info.value("formats").toArray()) {
        const QJsonObject o = v.toObject();
        const QJsonValue drm = o.value("has_drm");
        if (drm.toBool(false) || o.value("ext").toString() == QLatin1String("mhtml")) continue;
        Format f;
        f.part.id = o.value("format_id").toString();
        f.part.ext = o.value("ext").toString();
        const QString picture = o.value("vcodec").toString();
        f.sound = o.value("acodec").toString();
        f.seen = named(picture);
        f.heard = named(f.sound);
        if (f.part.id.isEmpty() || (!f.seen && !f.heard)) continue;
        f.part.codec = f.seen ? picture : f.sound;
        f.width = o.value("width").toInt();
        f.height = o.value("height").toInt();
        f.fps = o.value("fps").toDouble();
        f.rate = f.seen ? o.value("tbr").toDouble() : std::max(o.value("abr").toDouble(), o.value("tbr").toDouble());
        f.channels = o.value("audio_channels").toInt();
        f.language = o.value("language_preference").toInt(-1);
        f.preference = std::min(0, o.value("preference").toInt(0));
        f.plain = o.value("protocol").toString().startsWith(QLatin1String("http")) && !o.value("protocol").toString().contains(QLatin1String("dash"));
        f.drc = f.part.id.endsWith(QLatin1String("-drc")) || o.value("format_note").toString().contains(QLatin1String("DRC"));
        const QString range = o.value("dynamic_range").toString();
        f.sdr = range.isEmpty() || range == QLatin1String("SDR");
        double bytes = o.value("filesize").toDouble();
        if (bytes <= 0) bytes = o.value("filesize_approx").toDouble();
        if (bytes <= 0) bytes = f.rate * 125 * seconds;
        f.part.bytes = qint64(bytes);
        out << f;
    }
    return out;
}

int soundClass(const Format& f) {
    const bool enough = f.rate >= 96 || f.rate <= 0;
    if (f.sound.startsWith(QLatin1String("mp4a.40.2"))) return enough ? 4 : 2;
    if (f.sound.startsWith(QLatin1String("opus"))) return enough ? 3 : 1;
    return 0;
}

const Format* bestSound(const QVector<Format>& all) {
    const auto rank = [](const Format& f) {
        return std::make_tuple(f.preference, f.language, !f.drc, f.channels <= 2, soundClass(f), f.plain, f.rate);
    };
    const Format* best = nullptr;
    for (const Format& f : all) if (f.heard && !f.seen && (!best || rank(f) > rank(*best))) best = &f;
    return best;
}

const Format* bestPicture(const QVector<Format>& all, bool h264, int most, bool withSound) {
    const auto rank = [most](const Format& f) {
        const int across = f.across();
        const bool fits = across <= most;
        return std::make_tuple(f.preference, f.sdr, fits, fits ? across : -across, std::lround(f.fps), f.plain, f.rate);
    };
    const Format* best = nullptr;
    for (const Format& f : all)
        if (f.seen && isH264(f.part.codec) == h264 && f.heard == withSound && (!best || rank(f) > rank(*best))) best = &f;
    return best;
}
}

bool isH264(const QString& codec) { return codec.startsWith(QLatin1String("avc1")) || codec.startsWith(QLatin1String("avc3")) || codec.startsWith(QLatin1String("h264")); }

QString codecName(const QString& codec) {
    if (isH264(codec)) return QStringLiteral("H.264");
    if (codec.startsWith(QLatin1String("vp9")) || codec.startsWith(QLatin1String("vp09"))) return QStringLiteral("VP9");
    if (codec.startsWith(QLatin1String("av01"))) return QStringLiteral("AV1");
    if (codec.startsWith(QLatin1String("mp4a"))) return QStringLiteral("AAC");
    if (codec.startsWith(QLatin1String("opus"))) return QStringLiteral("Opus");
    return codec.section(QLatin1Char('.'), 0, 0).toUpper();
}

QStringList Choice::ids() const {
    QStringList out;
    if (picture.exists()) out << picture.id;
    if (sound.exists()) out << sound.id;
    return out;
}

QString Choice::text() const {
    QStringList out;
    if (picture.exists()) {
        if (width > 0 && height > 0) out << QStringLiteral("%1 × %2").arg(width).arg(height);
        if (fps > 0) out << QStringLiteral("%1 pictures a second").arg(std::lround(fps));
        out << codecName(picture.codec);
    } else if (sound.exists()) out << codecName(sound.codec);
    if (bytes() > 0) out << Audio::sizeText(bytes());
    return out.join(QStringLiteral(" · "));
}

Trouble choose(const QJsonObject& info, Want want, Choice* out) {
    *out = Choice{};
    out->title = info.value("title").toString().simplified();
    out->seconds = std::max(0.0, info.value("duration").toDouble());
    const QString live = info.value("live_status").toString();
    if (live == QLatin1String("post_live")) return Trouble::of(Trouble::Live, QStringLiteral("over"));
    if (live == QLatin1String("is_live") || info.value("is_live").toBool()) return Trouble::of(Trouble::Live);
    if (live == QLatin1String("is_upcoming")) return Trouble::of(Trouble::Upcoming);
    if (out->seconds > Audio::kMaxSeconds) return Trouble::of(Trouble::TooLong, Audio::clockText(out->seconds));

    const QVector<Format> all = formatsOf(info, out->seconds);
    if (all.isEmpty()) return Trouble::of(info.value("_has_drm").toBool() ? Trouble::Protected : Trouble::NoFormats);
    const Format* sound = bestSound(all);
    if (want == Want::Sound) {
        if (sound) { out->sound = sound->part; return {}; }
        const Format* both = nullptr;
        for (const Format& f : all)
            if (f.seen && f.heard && (!both || std::make_tuple(f.preference, soundClass(f), -f.part.bytes) > std::make_tuple(both->preference, soundClass(*both), -both->part.bytes))) both = &f;
        if (!both) return Trouble::of(Trouble::NoSound);
        out->sound = both->part;
        out->sound.codec = both->sound;
        return {};
    }

    const auto pick = [&](bool withSound) {
        const Format* easy = bestPicture(all, true, kSharpest, withSound);
        const Format* other = bestPicture(all, false, kSharpest, withSound);
        const Format* best = !easy ? other : !other || easy->across() >= std::min(kSharpEnough, other->across()) ? easy : other;
        if (best && best->part.bytes > kLarge && best->across() > kSmaller)
            if (const Format* less = bestPicture(all, isH264(best->part.codec), kSmaller, withSound); less && less->across() >= kSharpEnough && less->part.bytes < best->part.bytes) best = less;
        return best;
    };
    const Format* picture = pick(false);
    const Format* both = pick(true);
    if (!picture || (!sound && both)) { picture = both; out->together = both != nullptr; }
    if (!picture) return Trouble::of(Trouble::NoPicture);
    out->picture = picture->part;
    out->width = picture->width;
    out->height = picture->height;
    out->fps = picture->fps;
    if (!out->together && sound) out->sound = sound->part;
    return {};
}

}
