#include "LibraryWidgets.h"
#include "core/Paths.h"
#include "ui/Glass.h"

#include <QDesktopServices>
#include <QDialog>
#include <QBoxLayout>
#include <QCheckBox>
#include <QGuiApplication>
#include <QScreen>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QFormLayout>
#include <QDialogButtonBox>
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Collections.h"
#include "core/DelayProfiles.h"
#include "core/Humanizer.h"
#include "core/Midi.h"
#include "core/Preferences.h"
#include "core/Timing.h"
#include "core/Velocity.h"
#include "core/Notation.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Feedback.h"
#include "MidiImportDialog.h"
#include "core/SheetText.h"
#include "core/library/SheetLibrary.h"
#include <QPointer>
#include <QJsonDocument>

#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QInputDialog>
#include <QFileInfo>
#include <QLayout>
#include <QMimeData>
#include <QUrl>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSaveFile>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QWidget>

namespace Library {

QString relativeTime(const QDateTime& when) {
    if (!when.isValid()) return QStringLiteral("never");
    const QDateTime now = QDateTime::currentDateTime();
    const qint64 secs = when.secsTo(now);
    if (secs < 45) return QStringLiteral("just now");
    if (secs < 3600) return QStringLiteral("%1 min ago").arg(std::max<qint64>(1, secs / 60));
    const qint64 days = when.date().daysTo(now.date());
    if (days == 0) return QStringLiteral("%1 h ago").arg(secs / 3600);
    if (days == 1) return QStringLiteral("Yesterday");
    if (days < 7) return when.toString(QStringLiteral("dddd"));
    return when.date().year() == now.date().year() ? when.toString(QStringLiteral("d MMM")) : when.toString(QStringLiteral("d MMM yyyy"));
}

QString noteCount(const SheetEntry& e) {
    const Notation::Sheet s = Notation::parse(e.text);
    if (s.errorCount()) return QStringLiteral("%1 error%2").arg(s.errorCount()).arg(s.errorCount() == 1 ? "" : "s");
    return QStringLiteral("%1 note%2").arg(s.events.size()).arg(s.events.size() == 1 ? "" : "s");
}

QPixmap art(const SheetEntry& e, const QSize& size, qreal dpr) {
    QPixmap pm(size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF r(0, 0, size.width(), size.height());
    QPainterPath clip;
    clip.addRoundedRect(r, Corner::Paper, Corner::Paper);
    p.setClipPath(clip);
    if (!e.thumbnail.isEmpty()) {
        const QPixmap img(e.thumbnail);
        if (!img.isNull()) {
            const QPixmap scaled = img.scaled(size * dpr, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            p.drawPixmap(r, scaled, QRectF((scaled.width() - size.width() * dpr) / 2, (scaled.height() - size.height() * dpr) / 2,
                                          size.width() * dpr, size.height() * dpr));
            return pm;
        }
    }
    p.fillRect(r, t.raised);
    const Notation::Sheet s = Notation::parse(e.text);
    const int n = std::min<int>(int(s.events.size()), std::max(8, size.width() / 5));
    if (n == 0) {
        Icons::draw(p, "sheets", t.text3, r.center().x() - 10, r.center().y() - 10, 20);
        return pm;
    }
    const double step = (r.width() - 16) / n;
    for (int i = 0; i < n; ++i) {
        const auto& ev = s.events[i];
        int lo = 99, hi = 0;
        for (const auto& st : ev.steps)
            for (QChar c : st.keys) {
                const int k = Notation::pitchOf(c);
                if (k >= 0) { lo = std::min(lo, k); hi = std::max(hi, k); }
            }
        if (hi < lo) continue;
        const double h = r.height() - 20;
        const double y1 = r.bottom() - 10 - h * (hi / 60.0), y0 = r.bottom() - 10 - h * (lo / 60.0);
        const double x = 8 + i * step + step / 2;
        const QColor c = ev.steps.size() > 1 ? mix(t.text3, t.accent, 0.35) : mix(t.text3, t.text2, 0.4);
        p.setPen(QPen(c, std::clamp(step * 0.45, 1.5, 3.0), Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(x, y0 + 1.5), QPointF(x, y1 - 1.5));
    }
    return pm;
}

void clearLayout(QLayout* layout) {
    if (!layout) return;
    while (QLayoutItem* it = layout->takeAt(0)) {
        if (QWidget* w = it->widget()) { w->hide(); w->deleteLater(); }
        else if (QLayout* l = it->layout()) clearLayout(l);
        delete it;
    }
}

std::optional<SheetMeta> askSheetMeta(QWidget* parent, const SheetMeta& suggested) {
    QDialog dlg(parent ? parent->window() : nullptr);
    dlg.setWindowTitle("Save as a new sheet");
    auto* v = new QVBoxLayout(&dlg);
    v->addWidget(makeLabel("Your edits become a sheet of their own. The sheet you opened stays as it was.", 12, QFont::Normal, "3", true));
    auto* form = new QFormLayout;
    auto* name = new QLineEdit(suggested.name);
    name->setObjectName("saveAsName");
    name->setMaxLength(80);
    auto* author = new QLineEdit(suggested.author);
    auto* tags = new QLineEdit(suggested.tags.join(", "));
    tags->setPlaceholderText("e.g. practice, slow");
    tags->setAccessibleName("Tags");
    auto* description = new QPlainTextEdit(suggested.description);
    description->setFixedHeight(80);
    form->addRow("Name", name);
    form->addRow("Author", author);
    form->addRow("Tags", tags);
    form->addRow("Description", description);
    v->addLayout(form);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        if (name->text().simplified().isEmpty()) { name->setFocus(); return; }
        dlg.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    v->addWidget(buttons);
    name->selectAll();
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    SheetMeta m;
    m.name = name->text().simplified();
    m.author = author->text().simplified();
    for (const QString& t : tags->text().split(',', Qt::SkipEmptyParts)) if (!t.simplified().isEmpty()) m.tags << t.simplified();
    m.description = description->toPlainText().trimmed();
    return m;
}

std::optional<QString> askText(QWidget* parent, const QString& title, const QString& label, const QString& value,
                               const QString& okText) {
    QInputDialog dlg(parent ? parent->window() : nullptr);
    dlg.setWindowTitle(title);
    dlg.setLabelText(label);
    dlg.setTextValue(value);
    dlg.setOkButtonText(okText);
    applyNativeTitleBar(&dlg);
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return dlg.textValue().simplified();
}

bool confirm(QWidget* parent, const QString& title, const QString& text, const QString& detail, const QString& yes,
             bool destructive, bool* dontAsk) {
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, parent ? parent->window() : nullptr);
    if (!detail.isEmpty()) box.setInformativeText(detail);
    QPushButton* ok = box.addButton(yes, destructive ? QMessageBox::DestructiveRole : QMessageBox::AcceptRole);
    box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(destructive ? nullptr : ok);
    QCheckBox* quiet = nullptr;
    if (dontAsk) {
        quiet = new QCheckBox(QStringLiteral("Don't ask again"));
        quiet->setObjectName("dontAskAgain");
        box.setCheckBox(quiet);
    }
    applyNativeTitleBar(&box);
    box.exec();
    const bool agreed = box.clickedButton() == ok;
    if (dontAsk) *dontAsk = agreed && quiet->isChecked();
    return agreed;
}

int choose(QWidget* parent, const QString& title, const QString& text, const QString& detail,
           const QVector<Choice>& choices, int defaultIndex) {
    QDialog dlg(parent ? parent->window() : nullptr);
    dlg.setObjectName(QStringLiteral("choiceDialog"));
    dlg.setWindowTitle(title);
    applyNativeTitleBar(&dlg);
    auto* v = new QVBoxLayout(&dlg);
    v->setContentsMargins(24, 22, 24, 20);
    v->setSpacing(0);
    v->setSizeConstraint(QLayout::SetFixedSize);
    int result = -1;
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    row->addStretch();
    int buttonsW = 0;
    for (int i = 0; i < choices.size(); ++i) {
        const Choice& c = choices[i];
        auto* b = new Button(c.label, c.icon, i == defaultIndex ? Button::Primary : c.destructive ? Button::Danger : Button::Secondary);
        b->setObjectName(QStringLiteral("choice%1").arg(i));
        b->setAccessibleName(c.label);
        if (!c.tip.isEmpty()) b->setToolTip(c.tip);
        QObject::connect(b, &QAbstractButton::clicked, &dlg, [&dlg, &result, i] { result = i; dlg.accept(); });
        row->addWidget(b);
        buttonsW += b->sizeHint().width() + (i ? 8 : 0);
        if (i == defaultIndex) b->setFocus();
    }
    const QScreen* screen = parent ? parent->screen() : QGuiApplication::primaryScreen();
    const int screenW = screen ? screen->availableGeometry().width() - 80 : 1200;
    const int measure = std::min(std::clamp(buttonsW, 400, 680), screenW - 48);
    auto* head = makeLabel(text, 15, QFont::DemiBold, "1", true);
    head->setObjectName(QStringLiteral("choiceText"));
    head->setFixedWidth(std::max(measure, 0));
    v->addWidget(head);
    if (!detail.isEmpty()) {
        v->addSpacing(8);
        auto* d = makeLabel(detail, 13, QFont::Normal, "2", true);
        d->setObjectName(QStringLiteral("choiceDetail"));
        d->setFixedWidth(std::max(measure, 0));
        v->addWidget(d);
    }
    v->addSpacing(20);
    v->addLayout(row);
    dlg.exec();
    return result;
}

void openSheetsFolder() { QDesktopServices::openUrl(QUrl::fromLocalFile(Paths::sheetsDir())); }

namespace {
bool switchFolder(QWidget* parent, const QString& folder, bool move) {
    QString err;
    int moved = 0;
    if (!SheetStore::instance().changeFolder(folder, move, &err, &moved)) { notifyError(err); return false; }
    toast(move ? QStringLiteral("%1 sheet%2 moved to %3").arg(moved).arg(moved == 1 ? "" : "s").arg(QDir::toNativeSeparators(Paths::sheetsDir()))
               : QStringLiteral("Using the sheets in %1").arg(QDir::toNativeSeparators(Paths::sheetsDir())), "folder");
    Q_UNUSED(parent);
    return true;
}
}

bool chooseSheetsFolder(QWidget* parent) {
    const QString folder = QFileDialog::getExistingDirectory(parent ? parent->window() : nullptr, QStringLiteral("Choose a folder for your sheets"), Paths::sheetsDir());
    if (folder.isEmpty()) return false;
    if (QDir::cleanPath(folder).compare(QDir::cleanPath(Paths::sheetsDir()), Qt::CaseInsensitive) == 0) return false;
    QMessageBox box(QMessageBox::Question, QStringLiteral("Sheets folder"),
                    QStringLiteral("Use %1 for your sheets?").arg(QDir::toNativeSeparators(folder)), QMessageBox::NoButton, parent ? parent->window() : nullptr);
    box.setInformativeText(QStringLiteral("Move: your %1 sheets (with their versions and pictures) are copied there and checked, and only then "
                                          "removed from where they are now.\nUse as it is: shhh shows the sheets already in that folder. Yours stay "
                                          "where they are, and come back when you switch back.").arg(SheetStore::instance().all().size()));
    QPushButton* move = box.addButton(QStringLiteral("Move my sheets there"), QMessageBox::AcceptRole);
    QPushButton* use = box.addButton(QStringLiteral("Use it as it is"), QMessageBox::ActionRole);
    box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(move);
    applyNativeTitleBar(&box);
    box.exec();
    if (box.clickedButton() == move) return switchFolder(parent, folder, true);
    if (box.clickedButton() == use) return switchFolder(parent, folder, false);
    return false;
}

bool resetSheetsFolder(QWidget* parent) {
    if (!Paths::sheetsDirIsCustom()) return false;
    if (!confirm(parent, QStringLiteral("Sheets folder"), QStringLiteral("Move your sheets back to shhh's data folder?"),
                 QStringLiteral("They're copied and checked first. %1 is left with anything else in it.").arg(QDir::toNativeSeparators(Paths::sheetsDir())),
                 QStringLiteral("Move back"), false))
        return false;
    return switchFolder(parent, QString(), true);
}

static bool mayReplaceSheet(QWidget* parent) {
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    if (ap.inSession() && prefs.confirmSwitch()) {
        bool dontAsk = false;
        if (!confirm(parent, QStringLiteral("Switch sheets"), QStringLiteral("Stop playing “%1” and load another sheet?").arg(ap.sheetName()), {},
                     QStringLiteral("Switch"), false, &dontAsk))
            return false;
        if (dontAsk) {
            prefs.setConfirmSwitch(false);
            toast(QStringLiteral("shhh won't ask again. Settings › General brings the question back"), "play");
        }
    }
    if (ap.hasDraft() && !confirm(parent, QStringLiteral("Discard edits"),
            QStringLiteral("“%1” has edits that aren't saved to your library. Discard them?").arg(ap.sheetName()), {},
            QStringLiteral("Discard")))
        return false;
    return true;
}

bool loadIntoAutoplayer(const QString& id, QWidget* parent, bool go) {
    auto& ap = Autoplayer::instance();
    if (ap.sheetId() == id && !ap.hasDraft()) {
        if (go) navigateTo("autoplayer");
        return true;
    }
    if (!mayReplaceSheet(parent)) return false;
    QString err;
    if (!ap.loadSheet(id, &err)) { notifyError(err); return false; }
    if (go) navigateTo("autoplayer");
    toast(QStringLiteral("“%1” is ready").arg(ap.sheetName()), "play");
    return true;
}

bool loadUnsavedIntoAutoplayer(const QString& name, const QString& text, const QJsonObject& timing, QWidget* parent) {
    auto& ap = Autoplayer::instance();
    if (ap.hasDraft() && ap.text() == Notation::sanitize(text) && ap.draftTiming() == timing) return true;
    if (!mayReplaceSheet(parent)) return false;
    ap.loadDraft(name, text, timing);
    toast(QStringLiteral("“%1” is ready").arg(ap.sheetName()), "play");
    return true;
}

void noteCardImport(const QString& card, const QString& sheet, const QString& url) {
    auto& lib = SheetLibrary::instance();
    auto& store = SheetStore::instance();
    const LibraryContent c = lib.content(card);
    if (const SheetEntry* made = store.find(sheet); made && c.ok) {
        SheetMeta meta;
        meta.name = made->name;
        meta.author = c.author;
        meta.description = QStringLiteral("From “%1” on Trello%2: %3\nMIDI file: %4")
                               .arg(c.board, c.list.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(c.list), c.cardUrl,
                                    QUrl(url).fileName().isEmpty() ? url : QUrl::fromPercentEncoding(QUrl(url).fileName().toUtf8()));
        meta.tags = {QStringLiteral("Sheet Library"), c.board.left(32)};
        store.setMeta(sheet, meta);
    }
    lib.noteImported(card, sheet, url);
}

void importMidiFile(const QString& chosen, QWidget* parent, const std::function<QString(MidiImportDialog&)>& run) {
    QWidget* host = parent->window();
    QString path = chosen;
    if (path.isEmpty())
        path = QFileDialog::getOpenFileName(host, QStringLiteral("Import MIDI"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                            QStringLiteral("MIDI files (*.mid *.midi)"));
    if (path.isEmpty()) return;
    MidiImportDialog dlg(path, host);
    if (!dlg.loaded()) {
        notifyError(QStringLiteral("%1: %2").arg(QFileInfo(path).fileName(), dlg.error()));
        return;
    }
    const QString id = run ? run(dlg) : (dlg.exec() == QDialog::Accepted ? dlg.importedId() : QString());
    if (id.isEmpty()) return;
    const SheetEntry* e = SheetStore::instance().find(id);
    if (!e) return;
    const QString name = e->name;
    if (!loadIntoAutoplayer(id, parent, false)) {
        notifyInfo(QStringLiteral("“%1” was added to your library. The sheet here stays as it was").arg(name));
        return;
    }
    const bool timed = Autoplayer::instance().hasSourceTiming();
    toast(timed && !Autoplayer::instance().automatic() ? QStringLiteral("“%1” imported. Automatic playback follows the file's timing").arg(name)
                                                       : QStringLiteral("“%1” imported and ready").arg(name), "sound");
}

void playCard(const QString& card, QWidget* parent, const std::function<void()>& loaded) {
    static quint64 picks = 0;
    const quint64 pick = ++picks;
    auto& lib = SheetLibrary::instance();
    const LibraryContent c = lib.content(card);
    if (!c.ok) { notifyError(c.error); return; }
    const bool written = c.format == SheetExtract::Format::Text || c.format == SheetExtract::Format::Problem;
    if (written || c.midi.isEmpty()) {
        QString error;
        const QString sheet = lib.addToMySheets(card, &error);
        if (sheet.isEmpty()) { notifyError(error); return; }
        lib.noteLoaded(card);
        if (loadIntoAutoplayer(sheet, parent, false) && loaded) loaded();
        return;
    }
    if (const QString had = lib.mySheetFor(card); !had.isEmpty()) {
        lib.noteLoaded(card);
        if (loadIntoAutoplayer(had, parent, false) && loaded) loaded();
        return;
    }
    toast(QStringLiteral("Getting “%1”…").arg(c.title), "download");
    const QString before = Autoplayer::instance().sheetId();
    lib.fetchMidi(c.midi.first(), &lib, [card, pick, before, loaded, title = c.title, url = c.midi.first(), host = QPointer<QWidget>(parent)]
                  (const QString& path, const QString& error) {
        if (pick != picks || Autoplayer::instance().sheetId() != before) return;
        if (path.isEmpty()) { notifyError(error); return; }
        Midi::File file;
        QString why;
        if (!Midi::parseFile(path, &file, &why)) { notifyError(why); return; }
        const Midi::Options options = MidiImport::savedOptions(file);
        const Midi::Conversion made = Midi::convert(file, options, QFileInfo(path).fileName());
        if (!made.events) { notifyError(QStringLiteral("“%1” has no notes to play").arg(title)); return; }
        const QString name = title.simplified().left(80);
        const QString sheet = MidiImport::makeSheet(name.isEmpty() ? QStringLiteral("Sheet from Trello") : name, made, options.keys, &why);
        if (sheet.isEmpty()) { notifyError(why); return; }
        noteCardImport(card, sheet, url);
        SheetLibrary::instance().noteLoaded(card);
        if (loadIntoAutoplayer(sheet, host, false) && loaded && host) loaded();
    });
}

void rename(const QString& id, QWidget* parent) {
    const SheetEntry* e = SheetStore::instance().find(id);
    if (!e) return;
    const auto name = askText(parent, QStringLiteral("Rename sheet"), QStringLiteral("Name"), e->name, QStringLiteral("Rename"));
    if (!name || name->isEmpty() || *name == e->name) return;
    QString err;
    if (!SheetStore::instance().rename(id, *name, &err)) { notifyError(err); return; }
    toast(QStringLiteral("Renamed to “%1”").arg(*name), "pen");
}

void remove(const QString& id, QWidget* parent) {
    const SheetEntry* e = SheetStore::instance().find(id);
    if (!e) return;
    const int in = int(CollectionStore::instance().containing(id).size());
    const QString detail = QStringLiteral("Its version history goes too.%1 This can't be undone.")
        .arg(in ? QStringLiteral(" It's also removed from %1 collection%2.").arg(in).arg(in == 1 ? "" : "s") : QString());
    if (!confirm(parent, QStringLiteral("Delete sheet"), QStringLiteral("Delete “%1”?").arg(e->name), detail, QStringLiteral("Delete")))
        return;
    const QString name = e->name;
    if (!SheetStore::instance().remove(id)) { notifyError(QStringLiteral("Couldn't delete the sheet")); return; }
    toast(QStringLiteral("Deleted “%1”").arg(name), "trash");
}

const char* const kTextExportNote =
    "Saved as a text file (.txt), a sheet keeps only its notation: note settings, sections, bookmarks, loops and the "
    "sheet's configuration are left out. Use the standard shhh .json to keep them.";

bool hasSheetSettings(const QString& id) {
    const SheetState st = SheetStateStore::instance().get(id);
    auto notes = [](const QString& pid) {
        const DelayProfile* p = DelayStore::instance().find(pid);
        return p && (!p->notes.isEmpty() || !p->groups.isEmpty());
    };
    return notes(st.manualDelays) || notes(st.autoDelays) || !st.labels.isEmpty() || !st.bookmarks.isEmpty()
        || !st.loops.isEmpty() || !st.config.isEmpty();
}

void copyNotation(const QString& text, const QString& name) {
    if (text.trimmed().isEmpty()) { notifyInfo(QStringLiteral("There's no sheet to copy")); return; }
    QApplication::clipboard()->setText(text);
    toast(name.isEmpty() ? QStringLiteral("Sheet copied") : QStringLiteral("Copied “%1”").arg(name), "copy");
}

void copySheet(const QString& id) {
    if (const SheetEntry* e = SheetStore::instance().find(id)) copyNotation(e->text, e->name);
}

void exportSheet(const QString& id, QWidget* parent) {
    const SheetEntry* e = SheetStore::instance().find(id);
    if (!e) return;
    QString base = e->name;
    base.replace(QRegularExpression(R"([\\/:*?"<>|])"), "");
    QString filter;
    const QString textFilter = QStringLiteral("Plain text: notation only (*.txt)");
    const QString jsonFilter = QStringLiteral("shhh sheet: keeps note settings and configuration (*.json)");
    QString path = QFileDialog::getSaveFileName(parent ? parent->window() : nullptr, QStringLiteral("Export sheet"),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/" + base + ".json",
        jsonFilter + QStringLiteral(";;") + textFilter, &filter);
    if (path.isEmpty()) return;
    auto format = path.endsWith(QLatin1String(".json"), Qt::CaseInsensitive) || (!path.endsWith(QLatin1String(".txt"), Qt::CaseInsensitive) && filter == jsonFilter)
                      ? SheetStore::Format::Shhh : SheetStore::Format::Text;
    if (format == SheetStore::Format::Text && hasSheetSettings(id)) {
        QMessageBox box(QMessageBox::Information, QStringLiteral("Save as text"),
                        QStringLiteral("“%1” has note settings or a configuration that a text file can't hold.").arg(e->name),
                        QMessageBox::NoButton, parent ? parent->window() : nullptr);
        box.setInformativeText(QString::fromUtf8(kTextExportNote));
        QPushButton* json = box.addButton(QStringLiteral("Save as .json"), QMessageBox::AcceptRole);
        QPushButton* text = box.addButton(QStringLiteral("Save as text"), QMessageBox::DestructiveRole);
        box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
        box.setDefaultButton(json);
        applyNativeTitleBar(&box);
        box.exec();
        if (box.clickedButton() == json) {
            format = SheetStore::Format::Shhh;
            path = path.left(path.size() - 4) + QStringLiteral(".json");
        } else if (box.clickedButton() != text) {
            return;
        }
    }
    QString err;
    if (!SheetStore::instance().exportSheet(id, path, format, &err)) {
        notifyError(err.isEmpty() ? QStringLiteral("Couldn't export the sheet") : err);
        return;
    }
    if (format == SheetStore::Format::Text)
        notifyInfo(QStringLiteral("Exported “%1” as text: notation only. Use .json to keep note settings and configuration.").arg(e->name), "download");
    else
        toast(QStringLiteral("Exported “%1” with its note settings").arg(e->name), "download");
}

void exportMidi(const QString& id, QWidget* parent) {
    const SheetEntry* e = SheetStore::instance().find(id);
    if (!e) return;
    const Notation::Sheet sheet = Notation::parse(e->text);
    if (sheet.events.isEmpty()) { notifyError("This sheet has no notes to export"); return; }
    QString base = e->name;
    base.replace(QRegularExpression(R"([\\/:*?"<>|])"), "");
    const QString path = QFileDialog::getSaveFileName(parent ? parent->window() : nullptr, QStringLiteral("Export as MIDI"),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/" + base + ".mid", QStringLiteral("MIDI files (*.mid)"));
    if (path.isEmpty()) return;
    Timing::Input in;
    in.text = e->text;
    in.sheet = &sheet;
    in.source = Timing::sourceFor(e->timing, e->text, int(sheet.events.size()));
    for (int i = 0; i < sheet.events.size(); ++i) in.sourceIndex << i;
    in.manual = HumanizerStore::instance().manual();
    in.automatic = HumanizerStore::instance().automatic();
    if (const DelayProfile* d = DelayStore::instance().find(SheetStateStore::instance().get(id).autoDelays)) in.autoDelays = *d;
    in.seed = 1;
    in.holdMs = Preferences::instance().holdMs();
    in.keyLengths = Preferences::instance().chordKeyLengths();
    Velocity::Settings own;
    own.constant = 90;
    const QByteArray bytes = Midi::write(sheet, Timing::resolve(in), e->name, Preferences::instance().holdMs(),
                                         Velocity::resolve(own, sheet, {}, in.source, in.sourceIndex, in.seed));
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) { notifyError("Couldn't write the MIDI file"); return; }
    toast(QStringLiteral("Exported “%1” as MIDI").arg(e->name), "midi");
}

void toggleFavorite(const QString& id) {
    const SheetEntry* e = SheetStore::instance().find(id);
    if (!e) return;
    const bool on = !e->favorite;
    const QString name = e->name;
    if (SheetStore::instance().setFavorite(id, on))
        toast(on ? QStringLiteral("Added “%1” to Favorites").arg(name) : QStringLiteral("Removed “%1” from Favorites").arg(name),
              on ? "star-filled" : "star");
}

void fillCollectionsMenu(Menu* sub, const QString& id, QWidget* parent) {
    const auto& cols = CollectionStore::instance().userCollections();
    for (const Collection& c : cols) {
        const bool in = c.sheetIds.contains(id);
        const QString cid = c.id, cname = c.name;
        sub->add(c.name, in ? "check" : QString(), {}, [cid, cname, id, in] {
            auto& store = CollectionStore::instance();
            if (in ? store.removeSheet(cid, id) : store.addSheet(cid, id))
                toast(in ? QStringLiteral("Removed from “%1”").arg(cname) : QStringLiteral("Added to “%1”").arg(cname), "layers");
        }, false, true);
    }
    if (!cols.isEmpty()) sub->addSeparator();
    sub->add(QStringLiteral("New collection…"), "plus", {}, [id, parent] {
        const auto name = askText(parent, QStringLiteral("New collection"), QStringLiteral("Name"),
                                  CollectionStore::instance().uniqueName(QStringLiteral("New collection")), QStringLiteral("Create"));
        if (!name || name->isEmpty()) return;
        QString err;
        const QString cid = CollectionStore::instance().create(*name, &err);
        if (cid.isEmpty()) { notifyError(err); return; }
        CollectionStore::instance().addSheet(cid, id);
        toast(QStringLiteral("Added to “%1”").arg(CollectionStore::instance().find(cid).name), "layers");
    }, false, true);
}

bool isDropPlayable(const QString& path) {
    const QString s = path.toLower();
    return s.endsWith(QLatin1String(".mid")) || s.endsWith(QLatin1String(".midi")) || s.endsWith(QLatin1String(".txt"));
}

bool hasDropPlayable(const QMimeData* data) {
    if (!data || !data->hasUrls()) return false;
    for (const QUrl& u : data->urls()) if (u.isLocalFile()) return true;
    return false;
}

QStringList dropPaths(const QMimeData* data) {
    QStringList out;
    if (data) for (const QUrl& u : data->urls()) if (u.isLocalFile()) out << u.toLocalFile();
    return out;
}

bool hasDroppedText(const QMimeData* data) {
    if (!data || !data->hasText() || data->text().trimmed().isEmpty()) return false;
    if (data->hasUrls())
        for (const QUrl& u : data->urls()) if (u.isLocalFile()) return false;
    return true;
}

QString droppedText(const QMimeData* data) { return hasDroppedText(data) ? data->text() : QString(); }

QString importDroppedText(const QString& text, QString* said) {
    const SheetText::Recognized rec = SheetText::recognize(text);
    if (!rec.ok()) {
        const QString m = QStringLiteral("%1. Drop a sheet's notes, like  t y [uo] {asd}").arg(rec.reason);
        if (said) *said = m;
        notifyInfo(m, "sheets");
        return {};
    }
    const QString base = !rec.name.isEmpty() ? rec.name : QStringLiteral("Dropped sheet");
    const ImportResult r = rec.kind == SheetText::Recognized::ShhhSheet
        ? SheetStore::instance().importContent(QJsonDocument(rec.sheet).toJson(QJsonDocument::Compact), true, QStringLiteral("Dropped sheet"), base)
        : SheetStore::instance().importContent(rec.text.toUtf8(), false, QStringLiteral("Dropped text"), base);
    if (!r.ok) {
        const QString m = QStringLiteral("That sheet couldn't be added: %1").arg(r.message);
        if (said) *said = m;
        notifyError(m);
        return {};
    }
    QStringList parts;
    parts << QStringLiteral("%1 note%2").arg(rec.notes).arg(rec.notes == 1 ? "" : "s");
    if (rec.linesLeftOut) parts << QStringLiteral("%1 line%2 of words left out").arg(rec.linesLeftOut).arg(rec.linesLeftOut == 1 ? "" : "s");
    if (rec.errors) parts << QStringLiteral("%1 notation error%2 to fix").arg(rec.errors).arg(rec.errors == 1 ? "" : "s");
    const QString m = QStringLiteral("Recognized a %1: “%2”, %3").arg(rec.kind == SheetText::Recognized::ShhhSheet ? QStringLiteral("shhh sheet") : QStringLiteral("sheet"),
                                                                     r.name, parts.join(QStringLiteral(", ")));
    if (said) *said = m;
    if (rec.errors) notifyInfo(m, "sheets");
    else toast(m, "sheets");
    return r.id;
}

QString importAndLoad(const QStringList& paths, QWidget* parent, const std::function<QString(const QString&)>& importMidi) {
    QStringList unsupported, failed;
    QString lastId;
    int imported = 0;
    for (const QString& path : paths) {
        const QString file = QFileInfo(path).fileName();
        if (!isDropPlayable(path)) { unsupported << file; continue; }
        const QString lower = path.toLower();
        if (lower.endsWith(QLatin1String(".mid")) || lower.endsWith(QLatin1String(".midi"))) {
            QString id;
            if (importMidi) id = importMidi(path);
            else {
                MidiImportDialog dlg(path, parent ? parent->window() : nullptr);
                if (!dlg.loaded()) { failed << QStringLiteral("%1: %2").arg(file, dlg.error()); continue; }
                if (dlg.exec() == QDialog::Accepted) id = dlg.importedId();
            }
            if (!id.isEmpty()) { lastId = id; ++imported; }
            continue;
        }
        const QVector<ImportResult> results = SheetStore::instance().importFiles({path});
        const ImportResult r = results.value(0);
        if (r.ok) { lastId = r.id; ++imported; }
        else failed << QStringLiteral("%1: %2").arg(file, r.message.isEmpty() ? QStringLiteral("couldn't be read") : r.message);
    }
    if (!unsupported.isEmpty())
        notifyError(QStringLiteral("%1 can't be imported here: drop a MIDI file (.mid, .midi) or a text sheet (.txt)")
                        .arg(unsupported.size() == 1 ? QStringLiteral("“%1”").arg(unsupported.first())
                                                     : QStringLiteral("%1 files").arg(unsupported.size())));
    for (const QString& f : failed) notifyError(f);
    if (lastId.isEmpty()) return {};
    const SheetEntry* e = SheetStore::instance().find(lastId);
    if (!e) return {};
    const QString name = e->name;
    if (!loadIntoAutoplayer(lastId, parent, false)) {
        notifyInfo(QStringLiteral("“%1” was added to your library. The sheet playing stays loaded").arg(name), "upload");
        return {};
    }
    toast(imported == 1 ? QStringLiteral("“%1” imported and loaded").arg(name)
                        : QStringLiteral("%1 sheets imported. “%2” is loaded").arg(imported).arg(name), "upload");
    return lastId;
}

void showMenu(const QString& id, QWidget* parent, const QPoint& globalPos) {
    const SheetEntry* e = SheetStore::instance().find(id);
    if (!e) return;
    Menu m(parent);
    m.add(QStringLiteral("Load into Autoplayer"), "play", {}, [id, parent] { loadIntoAutoplayer(id, parent); });
    m.add(QStringLiteral("Open in Sheets"), "sheets", {}, [id] { navigateTo("sheets"); emit Bus::instance().openSheet(id); });
    m.add(QStringLiteral("Open in new window"), "window", {}, [id] { emit Bus::instance().openSheetWindow(id); });
    m.add(QStringLiteral("Edit notes in the Visual Viewer"), "eye", {}, [id, parent] {
        if (loadIntoAutoplayer(id, parent, false)) navigateTo("viewer");
    });
    m.add(QStringLiteral("Copy sheet"), "copy", {}, [id] { copySheet(id); });
    m.add(QStringLiteral("Add to queue"), "list", {}, [id] {
        Autoplayer::instance().enqueue(id);
        const SheetEntry* s = SheetStore::instance().find(id);
        toast(QStringLiteral("“%1” added to the queue (%2 waiting)").arg(s ? s->name : QString()).arg(Autoplayer::instance().queue().size()), "list");
    });
    m.addSeparator();
    m.add(e->favorite ? QStringLiteral("Remove from Favorites") : QStringLiteral("Add to Favorites"),
          e->favorite ? "star-filled" : "star", {}, [id] { toggleFavorite(id); });
    auto* sub = new Menu(&m);
    sub->setTitle(QStringLiteral("Collections"));
    sub->setIcon(Icons::icon("layers", Theme::p().text2));
    fillCollectionsMenu(sub, id, parent);
    m.addMenu(sub);
    m.addSeparator();
    m.add(QStringLiteral("Rename…"), "pen", {}, [id, parent] { rename(id, parent); });
    m.add(QStringLiteral("Export…"), "download", {}, [id, parent] { exportSheet(id, parent); });
    m.add(QStringLiteral("Export as MIDI…"), "midi", {}, [id, parent] { exportMidi(id, parent); });
    m.addSeparator();
    m.add(QStringLiteral("Delete…"), "trash", {}, [id, parent] { remove(id, parent); }, true);
    m.exec(globalPos);
}
}

StarButton::StarButton(const QString& sheetId, int size, QWidget* parent) : Interactive(parent), m_size(size) {
    setFixedSize(size, size);
    setFocusPolicy(Qt::TabFocus);
    setCursor(Qt::PointingHandCursor);
    setSheet(sheetId);
    connect(this, &QAbstractButton::clicked, this, [this] { Library::toggleFavorite(m_id); });
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] { setSheet(m_id); });
}

void StarButton::setSheet(const QString& id) {
    m_id = id;
    const SheetEntry* e = SheetStore::instance().find(id);
    const bool on = e && e->favorite;
    setEnabled(e != nullptr);
    setAccessibleName(on ? QStringLiteral("Remove from Favorites") : QStringLiteral("Add to Favorites"));
    setToolTip(accessibleName());
    update();
}

void StarButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const SheetEntry* e = SheetStore::instance().find(m_id);
    const bool on = e && e->favorite;
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (m_hover > 0.01) roundRect(p, r, Corner::Row, withAlpha(t.hover, m_hover));
    drawFocus(p, r, Corner::Row);
    const int is = m_size >= 28 ? 17 : 15;
    Icons::draw(p, on ? "star-filled" : "star", on ? t.warning : mix(t.text3, t.text, m_hover),
                (width() - is) / 2.0, (height() - is) / 2.0, is, 1.7);
}

SheetItem::SheetItem(const SheetEntry& e, Style style, QWidget* parent)
    : Interactive(parent), m_id(e.id), m_name(e.name), m_style(style) {
    const Notation::Sheet parsed = Notation::parse(e.text);
    m_error = parsed.errorCount() > 0;
    m_loaded = Autoplayer::instance().sheetId() == e.id && !Autoplayer::instance().hasDraft();
    m_sub = QStringLiteral("%1 · %2").arg(Library::noteCount(e), Library::relativeTime(e.modified));
    m_tags = e.tags.join(QStringLiteral("  ·  "));
    m_art = Library::art(e, style == Tile ? QSize(220, 92) : QSize(36, 36));
    setAccessibleName(e.name);
    setToolTip(e.description.isEmpty() ? e.name : e.name + QStringLiteral("\n") + e.description.left(200));
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(sizeHint().height());
    m_star = new StarButton(e.id, style == Tile ? 28 : 28, this);
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        Library::showMenu(m_id, this, mapToGlobal(pos));
    });
}

QSize SheetItem::sizeHint() const {
    switch (m_style) {
    case Tile: return {220, 168};
    case Compact: return {240, 48};
    default: return {300, 56};
    }
}

void SheetItem::resizeEvent(QResizeEvent* e) {
    Interactive::resizeEvent(e);
    if (m_style == Tile) m_star->move(width() - m_star->width() - 8, height() - m_star->height() - 10);
    else m_star->move(width() - m_star->width() - 10, (height() - m_star->height()) / 2);
}

void SheetItem::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton && !m_pickMode) emit opened(m_id);
}

void SheetItem::setPickMode(bool on) {
    m_pickMode = on;
    if (!on) m_picked = false;
    m_star->setVisible(!on);
    setAccessibleDescription(on ? QStringLiteral("Click to pick or unpick") : QString());
    update();
}

static void drawPickBox(QPainter& p, const QRectF& box, bool on, double hover) {
    const Palette& t = Theme::p();
    roundRect(p, box.adjusted(0.5, 0.5, -0.5, -0.5), Corner::Check, on ? t.accent : withAlpha(t.panel, 0.95),
              on ? t.accent : mix(t.borderStrong, t.text3, hover));
    if (on) Icons::draw(p, "check", t.onAccent, box.left() + 2, box.top() + 2, box.width() - 4, 2.2);
}

void SheetItem::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const bool sel = m_selected || isChecked() || m_picked;
    if (m_style == Tile) {
        Glass::instance().paint(p, this, r, Corner::Card, sel ? t.raised : mix(t.panel, t.hover, 0.6 * m_hover),
                                sel ? t.borderStrong : mix(t.border, t.borderStrong, m_hover), Glass::Layer::Card);
        drawFocus(p, r, Corner::Card);
        const QRectF artRect(r.left() + 8, r.top() + 8, r.width() - 16, 92);
        if (m_art.isNull() || qAbs(m_art.width() / m_art.devicePixelRatio() - artRect.width()) > 2)
            if (const SheetEntry* e = SheetStore::instance().find(m_id)) m_art = Library::art(*e, artRect.size().toSize());
        p.drawPixmap(artRect.topLeft(), m_art);
        if (m_pickMode) drawPickBox(p, QRectF(artRect.right() - 26, artRect.top() + 6, 20, 20), m_picked, m_hover);
        if (m_loaded) {
            const QFont f = uiFont(11, QFont::DemiBold);
            const int w = QFontMetrics(f).horizontalAdvance("Loaded") + 12;
            const QRectF tag(artRect.left() + 6, artRect.top() + 6, w, 18);
            roundRect(p, tag, Corner::Tag, t.accent);
            p.setFont(f);
            p.setPen(t.onAccent);
            p.drawText(tag, Qt::AlignCenter, "Loaded");
        }
        const double textW = r.width() - 24 - m_star->width();
        p.setFont(uiFont(13, QFont::DemiBold));
        p.setPen(t.text);
        p.drawText(QRectF(r.left() + 12, artRect.bottom() + 10, textW, 18), Qt::AlignVCenter,
                   QFontMetrics(p.font()).elidedText(m_name, Qt::ElideRight, int(textW)));
        p.setFont(uiFont(11));
        p.setPen(m_error ? t.danger : t.text3);
        p.drawText(QRectF(r.left() + 12, artRect.bottom() + 30, textW, 16), Qt::AlignVCenter,
                   QFontMetrics(p.font()).elidedText(m_sub, Qt::ElideRight, int(textW)));
        return;
    }
    if (sel) roundRect(p, r, Corner::Row, controlFill(t.raised, this), t.borderStrong);
    else roundRect(p, r, Corner::Row, withAlpha(t.hover, 0.7 * m_hover));
    drawFocus(p, r, Corner::Row);
    const double artSize = m_style == Compact ? 30 : 36;
    const QRectF artRect(10, (height() - artSize) / 2.0, artSize, artSize);
    if (m_pickMode)
        drawPickBox(p, QRectF(artRect.center().x() - 10, artRect.center().y() - 10, 20, 20), m_picked, m_hover);
    else if (const SheetEntry* e = SheetStore::instance().find(m_id); e && !e->thumbnail.isEmpty())
        p.drawPixmap(artRect, m_art, QRectF(0, 0, m_art.width(), m_art.height()));
    else {
        Icons::draw(p, "sheets", sel ? t.text : t.text2, artRect.center().x() - 9, artRect.center().y() - 9, 18);
    }
    double right = width() - 16 - m_star->width();
    if (m_loaded) {
        const QFont f = uiFont(11, QFont::Medium);
        const int w = QFontMetrics(f).horizontalAdvance("Loaded") + 16;
        const QRectF tag(right - w, (height() - 22) / 2.0, w, 22);
        roundRect(p, tag, Corner::Tag, withAlpha(t.accent, 0.10), withAlpha(t.accent, 0.25));
        p.setFont(f);
        p.setPen(t.accent);
        p.drawText(tag, Qt::AlignCenter, "Loaded");
        right = tag.left() - 8;
    }
    const double x = artRect.right() + 12;
    const QFont nf = uiFont(13, QFont::Medium);
    p.setFont(nf);
    p.setPen(t.text);
    const double top = m_style == Compact ? 6 : 9;
    p.drawText(QRectF(x, top, right - x, 18), Qt::AlignVCenter, QFontMetrics(nf).elidedText(m_name, Qt::ElideRight, int(right - x)));
    p.setFont(uiFont(12));
    p.setPen(m_error ? t.danger : t.text3);
    QString sub = m_sub;
    if (!m_tags.isEmpty() && m_style == Row) sub += QStringLiteral("  ·  ") + m_tags;
    p.drawText(QRectF(x, top + 18, right - x, 16), Qt::AlignVCenter,
               QFontMetrics(p.font()).elidedText(sub, Qt::ElideRight, int(right - x)));
}
