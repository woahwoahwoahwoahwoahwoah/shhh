#pragma once
#include <QImage>
#include <QRectF>
#include <QString>
#include <QVector>

// Text on a page, read by Windows itself (Windows.Media.Ocr, part of Windows 10 and 11): on this
// computer, nothing to download or send. shhh uses it for what the music recognizer misses —
// printed tempo marks ("♩ = 72") — and reads it in the languages Windows is set up for.
namespace Transcribe {

struct TextWord {
    QString text;
    QRectF box;                      // pixels of the image read
};

struct TextLine {
    QString text;
    QRectF box;
    QVector<TextWord> words;
};

// False (and `why`, in plain words) when Windows has no text recognition for the languages set
// up in Windows.
bool textRecognitionAvailable(QString* why = nullptr);
// The lines of text in `image`, top to bottom. Any thread; blocks while it reads (well under a
// second for a page). Empty (and `error`) when it can't read.
QVector<TextLine> recognizeText(const QImage& image, QString* error = nullptr);

} // namespace Transcribe
