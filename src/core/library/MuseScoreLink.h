#pragma once
#include <QString>

namespace Transcribe { class ScoreJob; }

struct MuseScoreLink {
    QString number;
    QString url;

    static MuseScoreLink parse(const QString& text);
    QString existingSheet() const;
    static QString save(const Transcribe::ScoreJob& job, const QString& name, QString* file, QString* error);
};
