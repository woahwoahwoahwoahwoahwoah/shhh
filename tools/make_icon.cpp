// Writes shhh's application icon — the one its windows and the taskbar show (Logo::appIcon)
// — as a Windows .ico, so the same icon is embedded in the executable at build time.
//   shhh_icon <out.ico>
#include "ui/Icons.h"

#include <QBuffer>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QPixmap>
#include <QtEndian>
#include <cstdio>

int main(int argc, char* argv[]) {
    // No window is shown: the offscreen platform is enough to paint.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    if (argc < 2) {
        std::fprintf(stderr, "usage: shhh_icon <out.ico>\n");
        return 2;
    }
    // The window icon is QIcon(Logo::appIcon(256)); Windows scales it for smaller sizes, so
    // each size here is that same image, scaled the same way.
    const QImage master = Logo::appIcon(256).toImage().convertToFormat(QImage::Format_ARGB32);
    const int sizes[] = {16, 20, 24, 32, 40, 48, 64, 96, 128, 256};
    QList<QByteArray> pngs;
    for (int s : sizes) {
        const QImage img = s == 256 ? master : master.scaled(s, s, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        pngs << png;
    }
    // ICO: a header, one directory entry per image, then the images (PNG, as Windows Vista+ reads).
    QByteArray ico;
    auto u16 = [&](quint16 v) { const quint16 le = qToLittleEndian(v); ico.append(reinterpret_cast<const char*>(&le), 2); };
    auto u32 = [&](quint32 v) { const quint32 le = qToLittleEndian(v); ico.append(reinterpret_cast<const char*>(&le), 4); };
    const int count = int(pngs.size());
    u16(0);
    u16(1);
    u16(quint16(count));
    quint32 offset = 6 + 16 * count;
    for (int i = 0; i < count; ++i) {
        const int s = sizes[i];
        ico.append(char(s >= 256 ? 0 : s));
        ico.append(char(s >= 256 ? 0 : s));
        ico.append(char(0));   // no palette
        ico.append(char(0));
        u16(1);                // planes
        u16(32);               // bits per pixel
        u32(quint32(pngs[i].size()));
        u32(offset);
        offset += quint32(pngs[i].size());
    }
    for (const QByteArray& png : pngs) ico += png;
    QFile out(QString::fromLocal8Bit(argv[1]));
    if (!out.open(QIODevice::WriteOnly) || out.write(ico) != ico.size()) {
        std::fprintf(stderr, "shhh_icon: can't write %s\n", argv[1]);
        return 1;
    }
    return 0;
}
