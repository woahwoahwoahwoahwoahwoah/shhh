#include "Glass.h"
#include "Theme.h"
#include "core/Paths.h"
#include "ui/components/Controls.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDialog>
#include <QEvent>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMovie>
#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>
#include <QTimer>
#include <QTransform>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <initguid.h>
#include <wincodec.h>
#endif

namespace {
constexpr qint64 kMaxAnimatedBytes = 32ll * 1024 * 1024;   // larger GIFs show still
constexpr int kMaxAnimatedFrames = 600;
constexpr qint64 kMaxAnimatedArea = 1920ll * 1200;
constexpr int kMaxStillSide = 3840;
constexpr int kFrameMs = 80;                                // an animation repaints at most ~12 times a second

QString fitKey(GlassSettings::Fit f) { return f == GlassSettings::Fit::Fit ? "fit" : f == GlassSettings::Fit::Center ? "center" : "fill"; }
GlassSettings::Fit fitFrom(const QString& s) {
    return s == QLatin1String("fit") ? GlassSettings::Fit::Fit : s == QLatin1String("center") ? GlassSettings::Fit::Center : GlassSettings::Fit::Fill;
}

// One pass of a box blur each way, over premultiplied 32-bit pixels (four bytes each).
void boxRows(const QImage& from, QImage& to, int r) {
    const int w = from.width(), h = from.height(), div = 2 * r + 1;
    const quint32 mul = (65536u + quint32(div) / 2) / quint32(div);
    for (int y = 0; y < h; ++y) {
        const uchar* in = from.constScanLine(y);
        uchar* out = to.scanLine(y);
        for (int c = 0; c < 4; ++c) {
            quint32 sum = 0;
            for (int i = -r; i <= r; ++i) sum += in[std::clamp(i, 0, w - 1) * 4 + c];
            for (int x = 0; x < w; ++x) {
                out[x * 4 + c] = uchar((sum * mul + 32768u) >> 16);
                sum += in[std::min(x + r + 1, w - 1) * 4 + c];
                sum -= in[std::max(x - r, 0) * 4 + c];
            }
        }
    }
}

void boxColumns(const QImage& from, QImage& to, int r) {
    const int bytes = from.width() * 4, h = from.height(), div = 2 * r + 1;
    const quint32 mul = (65536u + quint32(div) / 2) / quint32(div);
    std::vector<quint32> sum(size_t(bytes), 0);
    for (int i = -r; i <= r; ++i) {
        const uchar* row = from.constScanLine(std::clamp(i, 0, h - 1));
        for (int x = 0; x < bytes; ++x) sum[size_t(x)] += row[x];
    }
    for (int y = 0; y < h; ++y) {   // a row at a time: the memory is read in order
        uchar* out = to.scanLine(y);
        const uchar* in = from.constScanLine(std::min(y + r + 1, h - 1));
        const uchar* gone = from.constScanLine(std::max(y - r, 0));
        for (int x = 0; x < bytes; ++x) {
            out[x] = uchar((sum[size_t(x)] * mul + 32768u) >> 16);
            sum[size_t(x)] += quint32(in[x]) - quint32(gone[x]);
        }
    }
}

// Three passes each way: close to a gaussian. The radius counts in thirds of a pixel, shared out
// over the passes, so small changes of a slider show.
void blur(QImage& img, double radius) {
    const int thirds = int(std::lround(radius * 3));
    if (thirds <= 0 || img.width() < 2 || img.height() < 2) return;
    if (img.format() != QImage::Format_ARGB32_Premultiplied && img.format() != QImage::Format_RGB32)
        img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QImage other(img.size(), img.format());
    for (int pass = 0; pass < 3; ++pass) {
        const int r = std::min((thirds + pass) / 3, 80);
        if (r <= 0) continue;
        boxRows(img, other, r);
        boxColumns(other, img, r);
    }
}

// Without a picture: a quiet wash of the theme's own colors.
void paintWash(QPainter& p, const QRectF& r, const Palette& t) {
    QLinearGradient g(r.topLeft(), r.bottomRight());
    g.setColorAt(0, t.bg);
    g.setColorAt(1, mix(t.bg, t.accent, t.dark ? 0.16 : 0.10));
    p.fillRect(r, g);
    auto glow = [&](double fx, double fy, double radius, const QColor& c, double a) {
        QRadialGradient rg(QPointF(r.left() + r.width() * fx, r.top() + r.height() * fy), std::max(r.width(), r.height()) * radius);
        rg.setColorAt(0, withAlpha(c, a));
        rg.setColorAt(1, withAlpha(c, 0));
        p.fillRect(r, rg);
    };
    glow(0.12, 0.08, 0.55, t.accent, t.dark ? 0.22 : 0.14);
    glow(0.92, 0.95, 0.6, mix(t.accent, t.info, 0.5), t.dark ? 0.16 : 0.10);
}

#ifdef Q_OS_WIN
// Windows' own image codecs (WIC): WebP, where Windows has its WebP support.
QImage readWithWindows(const QString& path, QString* error) {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QImage out;
    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, reinterpret_cast<void**>(&factory));
    bool noCodec = false;
    if (SUCCEEDED(hr)) {
        hr = factory->CreateDecoderFromFilename(reinterpret_cast<LPCWSTR>(path.utf16()), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
        noCodec = FAILED(hr);
    }
    if (SUCCEEDED(hr)) hr = decoder->GetFrame(0, &frame);
    if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(&converter);
    if (SUCCEEDED(hr)) hr = converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    UINT w = 0, h = 0;
    if (SUCCEEDED(hr)) hr = converter->GetSize(&w, &h);
    if (SUCCEEDED(hr) && w > 0 && h > 0 && qint64(w) * h <= 16384ll * 16384) {
        out = QImage(int(w), int(h), QImage::Format_ARGB32_Premultiplied);
        if (out.isNull()) hr = E_OUTOFMEMORY;
        else hr = converter->CopyPixels(nullptr, UINT(out.bytesPerLine()), UINT(out.sizeInBytes()), out.bits());
    } else if (SUCCEEDED(hr)) hr = E_FAIL;
    if (FAILED(hr)) out = QImage();
    if (converter) converter->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (factory) factory->Release();
    if (SUCCEEDED(init)) CoUninitialize();
    if (out.isNull() && error)
        *error = noCodec ? QStringLiteral("Windows can't read WebP pictures here: its WebP support (“Webp Image Extensions”, from the Microsoft Store) isn't installed")
                         : QStringLiteral("The picture couldn't be read");
    return out;
}
#endif
} // namespace

// ============================================================ GlassSettings
GlassSettings GlassSettings::load() {
    QSettings& st = Paths::settings();
    GlassSettings s;
    auto num = [&](const char* key, int def, int lo, int hi) { return std::clamp(st.value(QStringLiteral("glass/") + key, def).toInt(), lo, hi); };
    s.enabled = st.value("glass/enabled", false).toBool();
    s.overall = num("overall", s.overall, 0, 100);
    s.intensity = num("intensity", s.intensity, 0, 100);
    s.transparency = num("transparency", s.transparency, 0, 100);
    s.blur = num("blur", s.blur, 0, 100);
    s.borders = num("borders", s.borders, 0, 100);
    s.highlights = num("highlights", s.highlights, 0, 100);
    s.dim = num("dim", s.dim, 0, 100);
    s.picture = st.value("glass/picture").toString();
    s.fit = fitFrom(st.value("glass/fit", "fill").toString());
    s.scale = num("scale", 100, 50, 200);
    s.focusX = num("focusX", 50, 0, 100);
    s.focusY = num("focusY", 50, 0, 100);
    s.animate = st.value("glass/animate", true).toBool();
    return s;
}

void GlassSettings::save() const {
    QSettings& st = Paths::settings();
    st.setValue("glass/enabled", enabled);
    st.setValue("glass/overall", overall);
    st.setValue("glass/intensity", intensity);
    st.setValue("glass/transparency", transparency);
    st.setValue("glass/blur", blur);
    st.setValue("glass/borders", borders);
    st.setValue("glass/highlights", highlights);
    st.setValue("glass/dim", dim);
    st.setValue("glass/picture", picture);
    st.setValue("glass/fit", fitKey(fit));
    st.setValue("glass/scale", scale);
    st.setValue("glass/focusX", focusX);
    st.setValue("glass/focusY", focusY);
    st.setValue("glass/animate", animate);
}

const QVector<GlassSettings::Look>& GlassSettings::looks() {
    static const QVector<Look> all = {
        // overall, frost, see-through, blur, borders, light, dimming
        {"Subtle", "A hint of depth: well covered and very soft.", 60, 30, 35, 65, 45, 40, 55},
        {"Balanced", "Soft and see-through in equal parts. How glass comes.", 70, 40, 60, 45, 50, 50, 40},
        {"Frosted", "Milky and diffuse, like etched glass.", 85, 85, 60, 90, 55, 60, 45},
        {"Clear", "Thin glass: your picture shows the most.", 90, 10, 85, 8, 60, 55, 35},
    };
    return all;
}

void GlassSettings::use(const Look& l) {
    overall = l.overall;
    intensity = l.intensity;
    transparency = l.transparency;
    blur = l.blur;
    borders = l.borders;
    highlights = l.highlights;
    dim = l.dim;
}

int GlassSettings::lookIndex() const {
    for (int i = 0; i < looks().size(); ++i) {
        GlassSettings s = *this;
        s.use(looks()[i]);
        if (s == *this) return i;
    }
    return -1;
}

// ==================================================================== Glass
Glass& Glass::instance() {
    static Glass g;
    return g;
}

Glass::Glass() {
    m_s = GlassSettings::load();
    // The picture is read when it's first needed (painting, Settings) — not at startup.
    // Saving waits for a pause: a slider being dragged would write the settings file at every step.
    m_saveTimer = new QTimer(this);
    m_saveTimer->setSingleShot(true);
    m_saveTimer->setInterval(400);
    connect(m_saveTimer, &QTimer::timeout, this, &Glass::commit);
    if (qApp) {
        qApp->installEventFilter(this);
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { if (m_saveTimer->isActive()) { m_saveTimer->stop(); m_s.save(); } });
    }
}

Glass::~Glass() = default;   // (QMovie is whole here)

bool Glass::eventFilter(QObject* o, QEvent* e) {
    if (e->type() != QEvent::Paint || !m_s.enabled || !o->isWidgetType()) return false;
    auto* w = static_cast<QWidget*>(o);
    if (!w->isWindow() || !qobject_cast<QDialog*>(w) || !covers(w)) return false;
    // Before the dialog paints: the backdrop, and its sheet as glass over it.
    QPainter p(w);
    paintWindow(p, w, w->rect(), Theme::p().sheet, Layer::Dialog);
    sheen(p, w->rect(), 0, Theme::p());
    return false;
}

void GlassRoot::paintEvent(QPaintEvent*) {
    Glass& g = Glass::instance();
    if (!g.covers(this)) {   // the stylesheet's background, as ever — unless a theme being edited is ahead of it
        if (!Theme::instance().settled()) QPainter(this).fillRect(rect(), Theme::p().bg);
        return;
    }
    QPainter p(this);
    g.paintWindow(p, window(), rect(), Theme::p().bg, Glass::Layer::Chrome);
}

QString Glass::folder() const { return Paths::sub(QStringLiteral("backgrounds")); }

QString Glass::fileFilter() { return QStringLiteral("Pictures (*.png *.jpg *.jpeg *.webp *.gif)"); }

QImage Glass::readPicture(const QString& path, QString* error) {
    const QFileInfo fi(path);
    if (!fi.isFile()) { if (error) *error = QStringLiteral("%1 isn't there").arg(fi.fileName()); return {}; }
    const QString ext = fi.suffix().toLower();
    if (!QStringList{"png", "jpg", "jpeg", "webp", "gif"}.contains(ext)) {
        if (error) *error = QStringLiteral("Choose a PNG, JPEG, WebP or GIF picture");
        return {};
    }
    QImageReader reader(path);
    reader.setAutoTransform(true);   // a photo taken sideways stands up
    if (reader.canRead()) {
        // Very large: read at most kMaxStillSide across (no memory spent on what can't show).
        const QSize full = reader.size();
        if (full.isValid() && std::max(full.width(), full.height()) > kMaxStillSide)
            reader.setScaledSize(full.scaled(kMaxStillSide, kMaxStillSide, Qt::KeepAspectRatio));
        QImage img = reader.read();
        if (!img.isNull()) return img;
    }
#ifdef Q_OS_WIN
    if (ext == QLatin1String("webp")) {
        QImage img = readWithWindows(path, error);
        if (!img.isNull() && std::max(img.width(), img.height()) > kMaxStillSide)
            img = img.scaled(kMaxStillSide, kMaxStillSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        return img;
    }
#endif
    if (error) *error = QStringLiteral("“%1” couldn't be read as a picture").arg(fi.fileName());
    return {};
}

void Glass::loadPicture() {
    stopMovie();
    m_still = QImage();
    m_frame = QImage();
    m_format.clear();
    m_frames = 0;
    m_note.clear();
    m_cache.clear();
    m_scaled.clear();
    m_soft = m_ambient = QImage();
    m_softKey = m_ambientKey = 0;
    m_seeThrough = false;
    ++m_pictureNo;
    ++m_generation;
    measurePicture();
    if (m_s.picture.isEmpty()) return;
    const QString path = QDir(folder()).filePath(m_s.picture);
    QString err;
    QImage img = readPicture(path, &err);
    if (img.isNull()) { m_note = err; return; }
    // Transparent parts stay so: the theme's colors show in them.
    if (img.hasAlphaChannel()) {
        m_still = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        const QImage small = m_still.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        for (int y = 0; y < small.height() && !m_seeThrough; ++y)
            for (int x = 0; x < small.width() && !m_seeThrough; ++x) m_seeThrough = qAlpha(small.pixel(x, y)) < 250;
    }
    if (!m_seeThrough) m_still = img.convertToFormat(QImage::Format_RGB32);
    m_format = QFileInfo(path).suffix().toUpper();
    if (m_format == QLatin1String("JPG")) m_format = QStringLiteral("JPEG");
    measurePicture();   // its brightest and darkest parts, for the veil
    if (m_format != QLatin1String("GIF")) return;
    auto movie = std::make_unique<QMovie>(path);
    movie->setCacheMode(QMovie::CacheNone);   // a frame at a time: little memory, any length
    m_frames = movie->frameCount();
    if (m_frames <= 1 && movie->isValid()) {
        // One frame: a still. (Some GIFs don't say how many until played: try one step.)
        if (!movie->jumpToNextFrame()) { m_frames = 1; return; }
        m_frames = std::max(2, movie->frameCount());
        movie->jumpToFrame(0);
    }
    const qint64 bytes = QFileInfo(path).size();
    const qint64 area = qint64(m_still.width()) * m_still.height();
    if (bytes > kMaxAnimatedBytes || area > kMaxAnimatedArea || m_frames > kMaxAnimatedFrames) {
        m_note = QStringLiteral("Too large to move smoothly (%1 MB · %2 × %3 · %4 frames): its first frame shows")
                     .arg(double(bytes) / (1024 * 1024), 0, 'f', 1).arg(m_still.width()).arg(m_still.height()).arg(m_frames);
        return;
    }
    m_movie = std::move(movie);
    connect(m_movie.get(), &QMovie::frameChanged, this, [this](int n) {
        m_frame = m_movie->currentImage().convertToFormat(m_seeThrough ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
        m_frameNo = n;
        if (m_lastFrame.isValid() && m_lastFrame.elapsed() < kFrameMs) return;   // repaints held to ~12 a second
        m_lastFrame.restart();
        emit frameChanged();
        for (QWidget* w : QApplication::topLevelWidgets())
            if (w->isVisible() && covers(w)) w->update();
    });
    static bool watching = false;
    if (!watching && qApp) {
        watching = true;
        connect(qApp, &QGuiApplication::applicationStateChanged, this, [this] { updateMotion(); });
    }
    updateMotion();
}

void Glass::stopMovie() {
    if (!m_movie) return;
    m_movie->stop();
    m_movie->disconnect(this);
    m_movie.reset();
}

// It moves only while it's wanted, glass is on and shhh is in front: nothing spent otherwise.
void Glass::updateMotion() {
    if (!m_movie) return;
    const bool run = m_s.enabled && m_s.animate && qApp && QGuiApplication::applicationState() == Qt::ApplicationActive;
    if (run && m_movie->state() != QMovie::Running) {
        if (m_movie->state() == QMovie::Paused) m_movie->setPaused(false);
        else m_movie->start();
    } else if (!run && m_movie->state() == QMovie::Running) {
        m_movie->setPaused(true);
    }
}

bool Glass::moving() const { load(); return m_movie && m_movie->state() == QMovie::Running; }

void Glass::measurePicture() {
    m_veilKey = 0;
    m_bright = m_dark = QColor();
    if (m_still.isNull()) return;
    const QImage small = m_still.scaled(48, 48, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    // Text must stay readable over the picture's brightest parts (dark themes) and its darkest
    // (light themes), not just its average: the mean color of its brightest and darkest fifth.
    QVector<QRgb> px;
    px.reserve(small.width() * small.height());
    for (int y = 0; y < small.height(); ++y)
        for (int x = 0; x < small.width(); ++x)
            if (const QRgb c = small.pixel(x, y); qAlpha(c) > 16) px << c;
    if (px.isEmpty()) return;
    auto lum = [](QRgb c) { return 0.2126 * qRed(c) + 0.7152 * qGreen(c) + 0.0722 * qBlue(c); };
    std::sort(px.begin(), px.end(), [&](QRgb a, QRgb b) { return lum(a) < lum(b); });
    auto average = [&](int from, int to) {
        double r = 0, g = 0, b = 0;
        for (int i = from; i < to; ++i) { r += qRed(px[i]); g += qGreen(px[i]); b += qBlue(px[i]); }
        const int n = std::max(1, to - from);
        return QColor(int(r / n), int(g / n), int(b / n));
    };
    const int fifth = std::max(1, int(px.size()) / 5);
    m_dark = average(0, fifth);
    m_bright = average(int(px.size()) - fifth, int(px.size()));
}

QString Glass::pictureInfo() const {
    load();
    if (m_s.picture.isEmpty()) return QStringLiteral("No picture: the theme's own colors");
    if (m_still.isNull()) return m_note.isEmpty() ? QStringLiteral("The picture couldn't be read") : m_note;
    if (m_movie) return QStringLiteral("Animated GIF · %1 × %2 · %3 frames").arg(m_still.width()).arg(m_still.height()).arg(m_frames);
    return QStringLiteral("%1 × %2 · %3").arg(m_still.width()).arg(m_still.height()).arg(m_format);
}

QImage Glass::source() const {
    if (m_movie && !m_frame.isNull()) return m_frame;
    return m_still;
}

bool Glass::setPicture(const QString& path, QString* error) {
    constexpr qint64 kMaxBytes = 100ll * 1024 * 1024;
    if (QFileInfo(path).size() > kMaxBytes) {
        if (error) *error = QStringLiteral("That picture is %1 MB: choose one under 100 MB").arg(QFileInfo(path).size() / (1024 * 1024));
        return false;
    }
    QString err;
    const QImage img = readPicture(path, &err);
    if (img.isNull()) { if (error) *error = err; return false; }
    // A copy of its own, named for its contents: the original can move or go.
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { if (error) *error = QStringLiteral("The picture couldn't be opened"); return false; }
    QCryptographicHash hash(QCryptographicHash::Sha1);
    if (!hash.addData(&f)) { if (error) *error = QStringLiteral("The picture couldn't be read"); return false; }
    f.close();
    const QString name = QString::fromLatin1(hash.result().toHex().left(16)) + QLatin1Char('.') + QFileInfo(path).suffix().toLower();
    const QString target = QDir(folder()).filePath(name);
    if (!QFileInfo::exists(target) && !QFile::copy(path, target)) {
        if (error) *error = QStringLiteral("The picture couldn't be copied into shhh's data folder");
        return false;
    }
    const QString old = m_s.picture;
    GlassSettings s = m_s;
    s.picture = name;
    s.focusX = s.focusY = 50;
    s.scale = 100;
    setSettings(s);
    // The one it replaced goes (only shhh's own copy — never your original).
    if (!old.isEmpty() && old != name) QFile::remove(QDir(folder()).filePath(old));
    return true;
}

void Glass::clearPicture() {
    if (m_s.picture.isEmpty()) return;
    const QString old = m_s.picture;
    GlassSettings s = m_s;
    s.picture.clear();
    setSettings(s);
    QFile::remove(QDir(folder()).filePath(old));
}

void Glass::setSettings(const GlassSettings& s, bool live) {
    if (s == m_s) return;
    const GlassSettings old = m_s;
    m_s = s;
    if (live) m_saveTimer->start();
    else { m_saveTimer->stop(); m_s.save(); }
    if (s.picture != old.picture) { if (m_loaded) loadPicture(); }
    else if (s.blur != old.blur || s.fit != old.fit || s.scale != old.scale || s.focusX != old.focusX || s.focusY != old.focusY) {
        // (The rest — dimming, transparency, frost, edges — is laid on while painting.)
        m_cache.clear();
        ++m_generation;
    }
    updateMotion();
    // The stylesheet holds the window's fill, the fields and the edge colors: restyled when those change.
    m_restylePending |= s.enabled != old.enabled
                        || (s.enabled && (s.borders != old.borders || s.overall != old.overall || s.transparency != old.transparency || s.intensity != old.intensity));
    const bool restyle = m_restylePending && !live;
    if (restyle) m_restylePending = false;
    emit changed(restyle);
}

void Glass::commit() {
    if (m_saveTimer->isActive()) {
        m_saveTimer->stop();
        m_s.save();
    }
    if (!m_restylePending) return;
    m_restylePending = false;
    emit changed(true);
}

bool Glass::hasPicture() const { load(); return !m_still.isNull(); }
bool Glass::animatedPicture() const { load(); return m_movie != nullptr; }
QString Glass::pictureNote() const { load(); return m_note; }

void Glass::reset() {
    const QString old = m_s.picture;
    setSettings(GlassSettings::defaults());
    if (!old.isEmpty()) QFile::remove(QDir(folder()).filePath(old));
}

void Glass::load() const {
    if (m_loaded) return;
    m_loaded = true;
    const_cast<Glass*>(this)->loadPicture();
}

bool Glass::covers(const QWidget* w) const {
    if (!m_s.enabled || !w) return false;
    const QWidget* win = w->window();
    if (!win || win->testAttribute(Qt::WA_TranslucentBackground)) return false;
    return win->property("glassBackdrop").toBool() || qobject_cast<const QDialog*>(win);
}

double Glass::alpha(Layer layer) const {
    const double t = m_s.transparency / 100.0 * m_s.overall / 100.0;
    switch (layer) {
    // Cards lie on the workspace, so their own share is smaller: together they stay well covered
    // (text sits mostly on them), while the window's frame and the gaps show the backdrop most.
    // What floats holds menus and controls over anything: covered the best.
    case Layer::Chrome: return 1.0 - 0.85 * t;
    case Layer::Workspace: return 1.0 - 0.75 * t;
    case Layer::Card: return 1.0 - 0.6 * t;
    case Layer::Dialog: return 1.0 - 0.7 * t;
    case Layer::Floating: return 1.0 - 0.5 * t;
    case Layer::Control: return std::max(0.12, 1.0 - 1.45 * t);   // thin: the surface it's on shows through
    }
    return 1.0;
}

QColor Glass::surface(const QColor& c, Layer layer, const QWidget* w) const {
    // (A control is as see-through on what floats — the Control Panel, a floater: its glass is under it.)
    return covers(w) || (m_s.enabled && layer == Layer::Control) ? tint(c, layer) : c;
}

QColor Glass::tint(const QColor& c, Layer layer) const { return tint(c, layer, Theme::instance().base()); }

QColor Glass::tint(const QColor& c, Layer layer, const Palette& t) const {
    const double frost = m_s.intensity / 100.0 * m_s.overall / 100.0;
    QColor out = mix(c, QColor(255, 255, 255), (t.dark ? 0.07 : 0.25) * frost);   // frost: a milky white
    out.setAlphaF(float(std::clamp(c.alphaF() * alpha(layer), 0.0, 1.0)));
    return out;
}

QColor Glass::pane(const QColor& c, double hover, const QColor& ink) const {
    if (!m_s.enabled) return c;
    const Palette& t = Theme::p();
    const double k = m_s.transparency / 100.0 * m_s.overall / 100.0;      // how see-through glass is now
    if (!ink.isValid()) {
        // Lighter than what it's on (clear glass darkens nothing), and thin.
        const double light = std::min(1.0, 2.0 * k) * (t.dark ? 0.30 : 0.55) + (t.dark ? 0.10 : 0.20) * m_s.intensity / 100.0 * m_s.overall / 100.0;
        QColor out = mix(c, QColor(255, 255, 255), std::min(0.9, light));
        out.setAlphaF(float(std::clamp((1.0 - 1.7 * k) + 0.14 * hover, 0.16, 1.0) * c.alphaF()));
        return out;
    }
    // Its label on it, over the darkest and the lightest that can be under it.
    const double wanted = std::min(4.5, Theme::contrast(ink, c) * 0.95);
    const QColor under[] = {t.panel, mix(t.panel, QColor(255, 255, 255), t.dark ? 0.22 : 0.6), mix(t.panel, t.bg, 0.8)};
    double a = std::clamp(1.0 - 0.85 * k + 0.14 * hover, 0.0, 1.0);
    for (; a < 1.0; a += 0.03) {
        const bool clear = std::all_of(std::begin(under), std::end(under), [&](const QColor& u) { return Theme::contrast(ink, mix(u, c, a)) >= wanted; });
        if (clear) break;
    }
    QColor out = c;
    out.setAlphaF(float(std::min(1.0, a) * c.alphaF()));
    return out;
}

void Glass::paintPane(QPainter& p, const QRectF& r, double radius, const QColor& fill, const QColor& line, double hover) const {
    const Palette& t = Theme::p();
    const double scaled = radius * t.radius, all = m_s.overall / 100.0;
    const double light = all * (0.35 + 0.65 * m_s.highlights / 100.0), edge = all * (0.4 + 0.6 * m_s.borders / 100.0);
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawRoundedRect(r, scaled, scaled);
    // Light falling on it: along the top, gone by the middle.
    QLinearGradient shine(r.topLeft(), r.bottomLeft());
    shine.setColorAt(0, withAlpha(Qt::white, (t.dark ? 0.10 : 0.45) * light + (t.dark ? 0.05 : 0.1) * hover * light));
    shine.setColorAt(0.5, withAlpha(Qt::white, (t.dark ? 0.02 : 0.10) * light));
    shine.setColorAt(1, withAlpha(Qt::white, 0));
    p.setBrush(shine);
    p.drawRoundedRect(r, scaled, scaled);
    // Its edge: lit from above in a dark theme; in a light one, the theme's line.
    QLinearGradient rim(r.topLeft(), r.bottomLeft());
    if (t.dark) {
        rim.setColorAt(0, withAlpha(Qt::white, std::min(0.6, 0.12 + 0.28 * edge + 0.14 * hover)));
        rim.setColorAt(1, withAlpha(Qt::white, std::min(0.4, 0.05 + 0.10 * edge + 0.08 * hover)));
    } else {
        rim.setColorAt(0, withAlpha(line.isValid() ? line : t.borderStrong, 0.75));
        rim.setColorAt(1, line.isValid() ? line : t.borderStrong);
    }
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QBrush(rim), 1.0));
    p.drawRoundedRect(r, scaled, scaled);
    p.restore();
}

// The veil, then a layer's tint: one color that does both, so a surface is filled once.
QColor Glass::over(const QColor& base, Layer layer, const Palette& t) const {
    const double v = veil(t);
    const QColor c = tint(base, layer, t);
    const double a = c.alphaF(), total = 1.0 - (1.0 - v) * (1.0 - a);
    if (total <= 0.0) return QColor(0, 0, 0, 0);
    auto channel = [&](double veiled, double tinted) { return float(std::clamp((veiled * v * (1.0 - a) + tinted * a) / total, 0.0, 1.0)); };
    return QColor::fromRgbF(channel(t.bg.redF(), c.redF()), channel(t.bg.greenF(), c.greenF()), channel(t.bg.blueF(), c.blueF()), float(total));
}

double Glass::veil() const { return veil(Theme::instance().base()); }

double Glass::veil(const Palette& t) const {
    load();
    if (m_still.isNull()) return 0;   // the theme's own colors: nothing to hold back
    quint64 key = m_generation;
    for (const QColor& c : {t.bg, t.sheet, t.panel, t.menu, t.text, t.text2}) key = key * 1000003ull ^ c.rgba();
    for (int n : {m_s.dim, m_s.transparency, m_s.overall, m_s.intensity}) key = key * 101 + quint64(n);
    key = key * 2 + 1;   // (never 0)
    if (key == m_veilKey) return m_veil;
    // The picture's brightest fifth (darkest, in a light theme) seen through each layer: text on it
    // must read clearly — or as well as it does on the plain theme, where that's less.
    const QColor worst = t.dark ? m_bright : m_dark;
    auto readable = [&](double v) {
        const QColor under = mix(worst.isValid() ? worst : t.bg, t.bg, v);
        auto seen = [&](const QColor& below, const QColor& base, Layer layer) {
            QColor c = tint(base, layer, t);
            const double a = c.alphaF();
            c.setAlphaF(1.0f);
            return mix(below, c, a);
        };
        auto clear = [&](const QColor& on, const QColor& plain) {
            return Theme::contrast(t.text, on) >= std::min(7.0, Theme::contrast(t.text, plain) * 0.9)
                   && Theme::contrast(t.text2, on) >= std::min(4.5, Theme::contrast(t.text2, plain) * 0.9);
        };
        const QColor chrome = seen(under, t.bg, Layer::Chrome);
        const QColor workspace = seen(chrome, t.sheet, Layer::Workspace);
        return clear(chrome, t.bg) && clear(workspace, t.sheet) && clear(seen(workspace, t.panel, Layer::Card), t.panel)
               && clear(seen(under, t.sheet, Layer::Dialog), t.sheet) && clear(seen(under, t.menu, Layer::Floating), t.menu);
    };
    double v = m_s.dim / 100.0 * 0.9;
    while (v < 1.0 && !readable(v)) v = std::min(1.0, v + 0.02);
    m_veilKey = key;
    m_veil = v;
    return v;
}

// The light falling on glass: a faint brightening from its top, with the highlights.
void Glass::sheen(QPainter& p, const QRectF& r, double radius, const Palette& t) const {
    const double s = m_s.highlights / 100.0 * m_s.overall / 100.0 * (t.dark ? 0.05 : 0.30);
    if (s < 0.004 || r.height() < 24) return;
    const double reach = std::min(r.height(), 120.0);
    QLinearGradient g(r.topLeft(), QPointF(r.left(), r.top() + reach));
    g.setColorAt(0, withAlpha(Qt::white, s));
    g.setColorAt(1, withAlpha(Qt::white, 0));
    p.save();
    p.setClipRect(QRectF(r.left(), r.top(), r.width(), reach), Qt::IntersectClip);
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawRoundedRect(r, radius, radius);
    p.restore();
}

QWidget* Glass::home() const {
    if (m_home) return m_home;
    for (QWidget* w : QApplication::topLevelWidgets())
        if (w->property("glassBackdrop").toBool()) { m_home = w; break; }
    return m_home;
}

void Glass::paint(QPainter& p, const QWidget* w, const QRectF& r, double radius, const QColor& base, const QColor& line, Layer layer) {
    const bool floating = layer == Layer::Floating;
    if (!m_s.enabled || r.isEmpty() || (!floating && !covers(w))) {
        roundRect(p, r, radius, base, line);
        return;
    }
    const Palette& t = Theme::p();
    const double scaled = radius * t.radius;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    if (floating) {
        // Its own piece of the backdrop, from where it stands in the window — or beside it, from the
        // nearest part of it.
        const QWidget* window = covers(w) ? w->window() : home();
        const double dpr = p.device() ? p.device()->devicePixelRatioF() : 1.0;
        const QSizeF whole = window ? QSizeF(window->size()) : QSizeF(1280, 800);
        QPointF at = r.topLeft();
        if (w && window) at += covers(w) ? QPointF(w->mapTo(window, QPoint(0, 0))) : QPointF(w->mapToGlobal(QPoint(0, 0)) - window->mapToGlobal(QPoint(0, 0)));
        at.setX(std::clamp(at.x(), 0.0, std::max(0.0, whole.width() - r.width())));
        at.setY(std::clamp(at.y(), 0.0, std::max(0.0, whole.height() - r.height())));
        const QPixmap pm = composed((whole * dpr).toSize(), dpr, Theme::instance().base());
        const double grow = std::max({1.0, r.width() / whole.width(), r.height() / whole.height()});   // larger than the window: drawn larger
        QBrush backdrop(pm);
        QTransform place;
        place.translate(r.left() - at.x() * grow, r.top() - at.y() * grow);
        place.scale(grow / dpr, grow / dpr);
        backdrop.setTransform(place);
        p.setRenderHint(QPainter::SmoothPixmapTransform, grow > 1.0);
        p.setPen(Qt::NoPen);
        p.setBrush(backdrop);
        p.drawRoundedRect(r, scaled, scaled);
        p.setBrush(over(base, layer, Theme::instance().base()));
        p.drawRoundedRect(r, scaled, scaled);
    } else {
        p.setPen(Qt::NoPen);
        p.setBrush(tint(base, layer));
        p.drawRoundedRect(r, scaled, scaled);
    }
    if (layer != Layer::Control && layer != Layer::Workspace) sheen(p, r, scaled, t);
    if (floating && t.edgeLight > 0) {
        p.save();
        p.setClipRect(QRectF(r.left(), r.top(), r.width(), 8), Qt::IntersectClip);
        roundRect(p, r.adjusted(1, 1, -1, -1), radius, QColor(), withAlpha(Qt::white, t.edgeLight));
        p.restore();
    }
    if (line.isValid()) roundRect(p, r, radius, QColor(), line);
    p.restore();
}

Palette Glass::adjust(const Palette& in) const {
    Palette p = in;
    const double k = m_s.overall / 100.0;
    const double b = (m_s.borders / 100.0 - 0.5) * 2.0 * k;   // −1 … 1: fainter … stronger
    auto edge = [&](QColor c) {
        if (b >= 0) return mix(c, p.dark ? QColor(255, 255, 255) : QColor(0, 0, 0), 0.20 * b);
        c.setAlphaF(std::clamp(c.alphaF() * (1.0 + 0.7 * b), 0.0, 1.0));
        return c;
    };
    p.border = edge(p.border);
    p.borderStrong = edge(p.borderStrong);
    p.borderHover = edge(p.borderHover);
    const double base = std::max(0.0, in.edgeLight);
    const double h = m_s.highlights / 100.0;
    const double target = h <= 0.5 ? base * (h / 0.5) : base + (h - 0.5) / 0.5 * 0.10;
    p.edgeLight = std::clamp(base + (target - base) * k, 0.0, 0.14);
    return p;
}

QRectF Glass::placement(const QSize& image, const QSizeF& out, const GlassSettings& s, double dpr) {
    if (image.isEmpty() || out.isEmpty()) return {};
    const double sx = out.width() / image.width(), sy = out.height() / image.height();
    const double whole = std::min(sx, sy);
    double f = s.fit == GlassSettings::Fit::Fit ? whole : s.fit == GlassSettings::Fit::Center ? std::min(dpr, whole) : std::max(sx, sy);
    f *= s.scale / 100.0;
    const QSizeF d(image.width() * f, image.height() * f);
    return QRectF(QPointF((out.width() - d.width()) * s.focusX / 100.0, (out.height() - d.height()) * s.focusY / 100.0), d);
}

QImage Glass::scaledPicture(int side) {
    const QImage src = source();
    const int longer = std::max(src.width(), src.height());
    if (src.isNull() || side <= 0 || side >= longer) return src;
    const bool still = !m_movie;
    if (still && m_scaled.contains(side)) return m_scaled.value(side);
    // From the closest larger size already there: less to read.
    QImage from = src;
    if (still)
        for (auto it = m_scaled.cbegin(); it != m_scaled.cend(); ++it)
            if (it.key() > side && std::max(it->width(), it->height()) < std::max(from.width(), from.height())) from = it.value();
    const QImage out = from.scaled(src.size().scaled(side, side, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                           .convertToFormat(m_seeThrough ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    if (still) m_scaled.insert(side, out);
    return out;
}

const QImage& Glass::soft() {
    // The picture's own size in steps of a fifth: while Scale is dragged, it's softened again now and
    // then rather than at every step, and how soft it looks is never a tenth off.
    const int size = int(std::lround(std::log2(std::max(1, m_s.scale) / 100.0) * 4));
    const quint64 key = ((m_pictureNo * 1009 + quint64(m_s.blur)) * 1009 + quint64(size + 100)) * 1009 + quint64(m_movie ? m_frameNo + 1 : 0);
    if (key == m_softKey && !m_soft.isNull()) return m_soft;
    // How soft, along a window 1600 px wide. A soft picture is worked small and drawn large: it
    // looks the same, for a fraction of the work.
    const double radius = 21.0 * m_s.blur / 100.0 / std::pow(2.0, size / 4.0);
    int side = radius < 0.4 ? 0 : radius < 2.5 ? 1600 : radius < 6.0 ? 800 : 400;
    if (m_movie) side = side ? std::min(side, 800) : 1200;   // a moving picture: always lighter work
    QImage img = scaledPicture(side);
    if (radius >= 0.4) blur(img, radius * std::max(img.width(), img.height()) / 1600.0);
    m_soft = img;
    m_softKey = key;
    return m_soft;
}

const QImage& Glass::ambient() {
    const quint64 key = m_pictureNo * 1009 + quint64(m_movie ? m_frameNo + 1 : 0);
    if (key == m_ambientKey && !m_ambient.isNull()) return m_ambient;
    QImage img = scaledPicture(160);
    blur(img, 14);
    m_ambient = img;
    m_ambientKey = key;
    return m_ambient;
}

// The softened picture, halved as often as it can be while staying larger than it's shown: drawn much
// smaller than it is, it would shimmer. (Kept: the scale being dragged draws it at a new size each time.)
const QImage& Glass::shownAt(const QSizeF& size) {
    const QImage& s = soft();
    if (m_halvesOf != s.cacheKey()) { m_halvesOf = s.cacheKey(); m_halves = {s}; }
    int i = 0;
    while (std::min(m_halves[i].width() / std::max(1.0, size.width()), m_halves[i].height() / std::max(1.0, size.height())) >= 2 && std::min(m_halves[i].width(), m_halves[i].height()) > 8) {
        if (++i == m_halves.size()) m_halves << m_halves.last().scaled(m_halves.last().size() / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    return m_halves[i];
}

QPixmap Glass::composed(const QSize& size, double dpr, const Palette& t) {
    load();
    const QSize px = size.expandedTo(QSize(1, 1));
    const bool picture = !m_still.isNull();
    const bool wash = !picture || m_seeThrough;
    quint64 key = (m_generation * 1000003ull) ^ quint64(std::lround(dpr * 100));
    key = key * 1009 + quint64(m_movie ? m_frameNo + 1 : 0);
    if (wash) for (const QColor& c : {t.bg, t.accent, t.info}) key = key * 1000003ull ^ c.rgba();
    for (int i = 0; i < m_cache.size(); ++i)
        if (m_cache[i].size == px && m_cache[i].key == key) {
            if (i + 1 < m_cache.size()) m_cache.append(m_cache.takeAt(i));   // the latest last
            return m_cache.last().pixmap;
        }
    QImage img(px, QImage::Format_RGB32);
    QPainter p(&img);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    if (wash) {   // broad gradients: drawn small, shown large
        QImage small((px / 4).expandedTo(QSize(2, 2)), QImage::Format_RGB32);
        QPainter sp(&small);
        paintWash(sp, QRectF(small.rect()), t);
        sp.end();
        p.drawImage(QRectF(img.rect()), small);
    }
    if (picture) {
        const QRectF at = placement(m_still.size(), QSizeF(px), m_s, dpr);
        if (!at.adjusted(-0.5, -0.5, 0.5, 0.5).contains(QRectF(img.rect()))) {
            // It doesn't reach every edge: around it, its own colors carried on, very soft.
            p.drawImage(placement(ambient().size(), QSizeF(px), GlassSettings::defaults(), 1.0), ambient());
        }
        p.drawImage(at, shownAt(at.size()));
    }
    p.end();
    while (m_cache.size() >= 5) m_cache.removeFirst();
    m_cache.append({px, key, QPixmap::fromImage(std::move(img))});
    return m_cache.last().pixmap;
}

void Glass::paintWindow(QPainter& p, const QWidget* window, const QRect& target, const QColor& base, Layer layer) {
    if (target.isEmpty()) return;
    const double dpr = window ? window->devicePixelRatioF() : 1.0;
    QPixmap pm = composed(QSize(int(std::ceil(target.width() * dpr)), int(std::ceil(target.height() * dpr))), dpr, Theme::instance().base());
    pm.setDevicePixelRatio(dpr);
    p.drawPixmap(target.topLeft(), pm);
    p.fillRect(target, over(base, layer, Theme::instance().base()));
}

void Glass::paintSample(QPainter& p, const QRectF& target, double radius, const QRectF& whole, const Palette& t, const QColor& base, Layer layer) {
    if (target.isEmpty() || whole.isEmpty()) return;
    const double dpr = p.device() ? p.device()->devicePixelRatioF() : 1.0;
    QBrush backdrop(composed((whole.size() * dpr).toSize(), dpr, t));
    QTransform place;
    place.translate(whole.left(), whole.top());
    place.scale(1.0 / dpr, 1.0 / dpr);
    backdrop.setTransform(place);
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(backdrop);
    p.drawRoundedRect(target, radius, radius);
    p.setBrush(over(base, layer, t));
    p.drawRoundedRect(target, radius, radius);
    sheen(p, target, radius, t);
    p.restore();
}
