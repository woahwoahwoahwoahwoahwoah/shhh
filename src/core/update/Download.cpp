#include "Download.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStorageInfo>
#include <QThread>
#include <QUrl>
#include <algorithm>
#include <vector>

namespace Update {

std::function<Http::Response(const Http::Request&)> fetch = [](const Http::Request& request) { return Http::get(request); };
int patienceMs = 1000;

namespace {
constexpr int kTries = 5, kHops = 5;

QString partOf(const QString& path) { return path + QStringLiteral(".part"); }
QString noteOf(const QString& path) { return path + QStringLiteral(".note"); }
QByteArray markOf(const Updates::Asset& a) { return a.sha256.toHex() + ' ' + QByteArray::number(a.size); }

QByteArray readAll(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

bool addFile(QCryptographicHash* hash, const QString& path, const Http::Cancel* cancel) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    std::vector<char> buffer(1024 * 1024);
    for (;;) {
        if (cancel && cancel->cancelled()) return false;
        const qint64 got = f.read(buffer.data(), qint64(buffer.size()));
        if (got < 0) return false;
        if (got == 0) return true;
        hash->addData(QByteArrayView(buffer.data(), got));
    }
}

bool moved(int status) { return status == 301 || status == 302 || status == 303 || status == 307 || status == 308; }

QString megabytes(qint64 bytes) { return QStringLiteral("%1 MB").arg(std::max<qint64>(1, bytes / 1000000)); }
}

bool trustedHost(const QString& host) {
    return host.compare(QLatin1String("github.com"), Qt::CaseInsensitive) == 0 || host.endsWith(QLatin1String(".githubusercontent.com"), Qt::CaseInsensitive);
}

QByteArray hashOf(const QString& path, const Http::Cancel* cancel) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return addFile(&hash, path, cancel) ? hash.result() : QByteArray();
}

void forgetDownload(const QString& path) {
    for (const QString& p : {path, partOf(path), noteOf(path)}) QFile::remove(p);
}

qint64 downloadedSoFar(const Updates::Asset& asset, const QString& path) {
    if (QFileInfo(path).size() == asset.size) return asset.size;
    return readAll(noteOf(path)) == markOf(asset) ? std::min(asset.size, QFileInfo(partOf(path)).size()) : 0;
}

bool download(const Updates::Asset& asset, const QString& path, const Http::Cancel& cancel, const Step& step, QString* error) {
    const auto fail = [&](const QString& why) {
        *error = why;
        return false;
    };
    if (!asset.valid()) return fail(QStringLiteral("GitHub gives no checksum for this release, so shhh won't install it by itself"));
    QDir().mkpath(QFileInfo(path).absolutePath());
    if (QFileInfo(path).size() == asset.size && hashOf(path, &cancel) == asset.sha256) {
        if (step) step(asset.size, asset.size);
        return true;
    }
    QFile::remove(path);

    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 have = downloadedSoFar(asset, path);
    if (have > 0 && !addFile(&hash, partOf(path), &cancel)) {
        hash.reset();
        have = 0;
    }
    if (cancel.cancelled()) return fail(QStringLiteral("Cancelled"));
    if (have == 0) {
        forgetDownload(path);
        QSaveFile note(noteOf(path));
        if (!note.open(QIODevice::WriteOnly) || note.write(markOf(asset)) < 0 || !note.commit())
            return fail(QStringLiteral("shhh couldn't write to its data folder: %1").arg(note.errorString()));
    }
    const qint64 room = QStorageInfo(QFileInfo(path).absolutePath()).bytesAvailable();
    if (room >= 0 && room < asset.size - have + 20 * 1000 * 1000)
        return fail(QStringLiteral("There isn't enough free space for the download: it needs %1, and %2 are free").arg(megabytes(asset.size - have), megabytes(room)));
    QFile file(partOf(path));
    if (!file.open(have ? QIODevice::Append : QIODevice::WriteOnly)) return fail(QStringLiteral("The download couldn't be saved: %1").arg(file.errorString()));
    if (step) step(have, asset.size);

    QString why;
    int tries = 0;
    while (have < asset.size) {
        const qint64 before = have;
        QString url = asset.url, broken;
        Http::Response r;
        for (int hop = 0;; ++hop) {
            Http::Request q;
            if (!Http::splitUrl(url, &q.host, &q.pathAndQuery) || !trustedHost(q.host) || hop > kHops) {
                file.close();
                return fail(QStringLiteral("The download pointed somewhere other than GitHub, so shhh stopped it"));
            }
            q.follow = false;
            q.timeoutMs = 30000;
            q.cancel = &cancel;
            if (have > 0) q.headers << QStringLiteral("Range: bytes=%1-").arg(have);
            bool first = true;
            q.sink = [&](int status, const char* data, qint64 size) {
                if (first && status == 200 && have > 0) {
                    if (!file.resize(0) || !file.seek(0)) { broken = file.errorString(); return false; }
                    hash.reset();
                    have = 0;
                }
                first = false;
                if (have + size > asset.size) { broken = QStringLiteral("it is larger than GitHub says"); return false; }
                if (file.write(data, size) != size) { broken = file.errorString(); return false; }
                hash.addData(QByteArrayView(data, size));
                have += size;
                if (step) step(have, asset.size);
                return true;
            };
            r = fetch(q);
            if (!moved(r.status) || r.location.isEmpty()) break;
            url = QUrl(url).resolved(QUrl(r.location)).toString(QUrl::FullyEncoded);
        }
        file.flush();
        if (cancel.cancelled()) return fail(QStringLiteral("Cancelled"));
        if (!broken.isEmpty()) {
            file.close();
            forgetDownload(path);
            return fail(QStringLiteral("The download couldn't be saved: %1").arg(broken));
        }
        if (have >= asset.size) break;
        if (r.status == 416 && have > 0) {
            if (!file.resize(0) || !file.seek(0)) return fail(QStringLiteral("The download couldn't be saved: %1").arg(file.errorString()));
            hash.reset();
            have = 0;
        } else if (r.status >= 400 && r.status < 500 && r.status != 408 && r.status != 429) {
            file.close();
            return fail(QStringLiteral("GitHub no longer has this download (error %1)").arg(r.status));
        }
        why = !r.error.isEmpty() ? r.error : r.status >= 400 ? QStringLiteral("GitHub answered with an error (%1)").arg(r.status) : QStringLiteral("The connection was cut");
        tries = have > before ? 1 : tries + 1;
        if (tries >= kTries) {
            file.close();
            return fail(why + QStringLiteral(". What is downloaded so far is kept"));
        }
        QElapsedTimer rest;
        rest.start();
        const int pause = std::max(r.retryAfterSeconds > 0 ? std::min(r.retryAfterSeconds, 60) * 1000 : 0, patienceMs << (tries - 1));
        while (rest.elapsed() < pause) {
            if (cancel.cancelled()) return fail(QStringLiteral("Cancelled"));
            QThread::msleep(50);
        }
    }
    file.close();
    if (hash.result() != asset.sha256) {
        forgetDownload(path);
        return fail(QStringLiteral("The download doesn't match the checksum GitHub gives for it, so shhh threw it away"));
    }
    if (!QFile::rename(partOf(path), path)) return fail(QStringLiteral("The download couldn't be saved under its name"));
    QFile::remove(noteOf(path));
    return true;
}

}
