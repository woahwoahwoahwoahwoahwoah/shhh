#pragma once
#include <QStringList>
#include <QVector>

struct PageInfo {
    QString key, title, icon, group;
};

inline const QVector<PageInfo>& pageList() {
    static const QVector<PageInfo> pages{
        {"dashboard", "Dashboard", "dashboard", {}},
        {"autoplayer", "Autoplayer", "play", "Play"},
        {"viewer", "Visual Viewer", "eye", "Play"},
        {"piano", "Piano Visualizer", "piano", "Play"},
        {"humanizer", "Note Configuration", "settings", "Play"},
        {"humanization", "Smart Humanization", "wand", "Play"},
        {"library", "Sheet Library", "library", "Library"},
        {"sheets", "Sheets", "sheets", "Library"},
        {"collections", "Collections", "layers", "Library"},
        {"midi", "MIDI Importer", "midi", "Transcribe"},
        {"librescore", "LibreScore", "clef", "Transcribe"},
        {"transcribe", "PDF Transcriber", "transcribe", "Transcribe"},
        {"audio", "Audio Reader", "waveform", "Transcribe"},
        {"video", "Synthesia Video Reader", "film", "Transcribe"},
        {"history", "Playback History", "history", "Insights"},
        {"statistics", "Statistics", "chart", "Insights"},
        {"settings", "Settings", "gear", {}},
    };
    return pages;
}
