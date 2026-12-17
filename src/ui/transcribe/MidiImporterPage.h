#pragma once
#include "ui/pages/Page.h"

#include <QJsonArray>
#include <functional>

class QLabel;
class QVBoxLayout;
class Card;
class MidiImportView;

// Transcribe › MIDI Importer: a MIDI file (.mid, .midi) into a shhh sheet.
//
//   Start   drop a MIDI file or choose one; how files are read (the defaults every file opens
//           with: drums, the chord window, notes out of range, a line per bar); the files
//           imported here before, each with its sheet to play or open.
//   File    the file read: its tracks to pick, the options, the sheet shown before it's made and
//           what was left out — then Import, or Import and play (shhh's MIDI import, in place).
//
// A file that can't be read is named with what's wrong with it, and nothing is made.
class MidiImporterPage : public Page {
    Q_OBJECT
public:
    MidiImporterPage();
    void activated() override;

    enum class View { Start, File };
    View view() const { return m_view; }
    // Opens a MIDI file (as dropping it here does). False (and `error`) when it can't be read.
    bool openFile(const QString& path, QString* error = nullptr);
    void chooseFile();                          // asks for a file, then openFile()
    void closeFile();                           // back to the start, nothing made
    MidiImportView* importView() const { return m_import; }
    QString lastSheet() const { return m_lastSheet; }   // the sheet made last here ("" when none, or deleted)
    QStringList historySheets() const;          // the sheets in "Imported here", newest first

protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    QWidget* buildStart();
    QWidget* buildSettings();
    void showView(View v);
    void imported(const QString& id, bool play);
    void refreshResult();
    void rebuildHistory();
    QJsonArray history() const;
    void setHistory(const QJsonArray& entries);

    View m_view = View::Start;
    QWidget* m_start = nullptr;
    QWidget* m_fileView = nullptr;
    QWidget* m_dropZone = nullptr;
    Card* m_error = nullptr;                    // the last file that couldn't be read, and why
    QLabel* m_errorText = nullptr;
    Card* m_result = nullptr;                   // the sheet just made, and where to take it
    QLabel* m_resultText = nullptr;
    MidiImportView* m_import = nullptr;
    QVBoxLayout* m_historyList = nullptr;
    QString m_lastSheet, m_lastFile;
    std::function<void()> m_syncSettings;       // the defaults shown, made to match the saved ones
};
