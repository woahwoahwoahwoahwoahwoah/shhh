#include "MidiTracksPanel.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/SheetDocument.h"
#include "core/SheetStore.h"
#include "core/Timing.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"

#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMap>
#include <QVBoxLayout>

namespace {
struct TrackInfo {
    int index = 0;
    QString name;
    int keys = 0;
};

QVector<TrackInfo> tracksOf(const SheetEntry& e) {
    QVector<TrackInfo> out;
    const QJsonObject& t = e.timing;
    if (t.isEmpty() || t.value("textHash").toString() != Timing::textHash(e.text)) return out;
    const QJsonArray list = t.value("trackList").toArray();
    if (list.size() < 2) return out;
    QMap<int, int> counts;
    for (const QJsonValue& ev : t.value("events").toArray())
        for (const QJsonValue& k : ev.toObject().value("k").toArray()) ++counts[k.toInt()];
    for (const QJsonValue& v : list) {
        const QJsonObject o = v.toObject();
        const int i = o.value("i").toInt();
        out << TrackInfo{i, o.value("n").toString().trimmed(), counts.value(i)};
    }
    return out;
}
}

MidiTracksPanel::MidiTracksPanel(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("midiTracks"));
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);
    m_note = makeLabel(QStringLiteral("For a sheet imported from a MIDI file with more than one track."), 11, QFont::Normal, "3", true);
    m_note->setObjectName(QStringLiteral("midiTracksNote"));
    v->addWidget(m_note);
    auto* host = new QWidget;
    m_list = new QVBoxLayout(host);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(2);
    v->addWidget(host);
    connect(&Autoplayer::instance(), &Autoplayer::sheetChanged, this, &MidiTracksPanel::sync);
    connect(&SheetStore::instance(), &SheetStore::changed, this, &MidiTracksPanel::sync);
    sync();
}

void MidiTracksPanel::sync() {
    const QString id = Autoplayer::instance().sheetId();
    const SheetEntry* e = Autoplayer::instance().hasDraft() ? nullptr : SheetStore::instance().find(id);
    const QVector<TrackInfo> tracks = e ? tracksOf(*e) : QVector<TrackInfo>{};
    const QString key = tracks.isEmpty() ? QString() : id + QString::fromUtf8(QJsonDocument(e->timing.value("muted").toArray()).toJson());
    m_note->setVisible(tracks.isEmpty());
    m_tracks = int(tracks.size());
    m_playing = 0;
    if (e) for (const TrackInfo& t : tracks) m_playing += !SheetPlan::mutedTracks(e->timing).contains(t.index);
    if (key == m_shownFor) return;
    m_shownFor = key;
    while (QLayoutItem* item = m_list->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }
    if (tracks.isEmpty()) return;
    const QSet<int> muted = SheetPlan::mutedTracks(e->timing);
    for (const TrackInfo& t : tracks) {
        const QString name = t.name.isEmpty() ? QStringLiteral("Track %1").arg(t.index + 1) : t.name;
        auto* on = new CheckBox(name, !muted.contains(t.index));
        on->setObjectName(QStringLiteral("midiTrackOn-%1").arg(t.index));
        on->setDetail(QStringLiteral("%1 note%2").arg(t.keys).arg(t.keys == 1 ? "" : "s"));
        on->setToolTip(QStringLiteral("Play “%1”, or leave its notes out, of playing and of every view of the sheet. Nothing is imported again.").arg(name));
        auto* row = on;
        const QString sheetId = id;
        const int index = t.index;
        connect(on, &QAbstractButton::toggled, this, [this, sheetId, index, name, on](bool play) {
            const SheetEntry* sheet = SheetStore::instance().find(sheetId);
            if (!sheet) return;
            QSet<int> off = SheetPlan::mutedTracks(sheet->timing);
            if (play) off.remove(index);
            else off.insert(index);
            if (off.size() >= tracksOf(*sheet).size()) {
                on->setCheckedSilently(true);
                toast(QStringLiteral("At least one track stays on"), "info");
                return;
            }
            if (!SheetStore::instance().setTiming(sheetId, SheetPlan::withMutedTracks(sheet->timing, off))) {
                on->setCheckedSilently(!play);
                toast(QStringLiteral("Couldn't save the sheet"), "info");
                return;
            }
            toast(play ? QStringLiteral("“%1” plays again").arg(name) : QStringLiteral("“%1” is left out").arg(name), "layers");
        });
        m_list->addWidget(row);
    }
}
