#pragma once
#include "core/Midi.h"

#include <QDialog>

class QLineEdit;
class QLabel;
class QVBoxLayout;
class SheetEditor;
class Button;

// A MIDI file turned into a sheet: its tracks to pick, the options (drums, the chord window,
// notes out of range, a line per bar), the converted sheet shown before anything is saved and
// what was left out, then Import (or Import and play). Nothing is saved until Import is pressed.
// The MIDI Importer page shows it in place; the MIDI import dialog (Sheets, the Autoplayer, files
// dropped to play) shows it in a window.
class MidiImportView : public QWidget {
    Q_OBJECT
public:
    explicit MidiImportView(QWidget* parent = nullptr);
    // Reads the file and shows it (the options as last used). False (and `error`) when it can't be
    // read; what was shown before is cleared.
    bool load(const QString& path, QString* error = nullptr);
    void clear();                                   // nothing shown
    bool loaded() const { return m_ok; }
    QString path() const { return m_path; }
    const Midi::File& file() const { return m_file; }
    QString summary() const;                        // "Format 1 · 2 tracks · 380 notes · 1:24 · 480 ticks per beat"
    Midi::Options& options() { return m_options; }
    void reconvert();
    const Midi::Conversion& conversion() const { return m_conversion; }
    QString importSheet(const QString& name = {});  // the name typed when empty; returns the new sheet id
    QString importedId() const { return m_importedId; }
    bool loadAfter() const { return m_loadAfter; }
    void setCancelText(const QString& text);        // the button beside Import ("Cancel" in the dialog)
signals:
    void imported(const QString& id, bool play);    // Import (play: Import and play) made a sheet
    void cancelRequested();
    void converted();                               // the sheet was made again with other options

private:
    void build();
    void rebuildTracks();
    QString m_path, m_importedId, m_cancelText = QStringLiteral("Cancel");
    bool m_ok = false;
    bool m_loadAfter = false;
    Midi::File m_file;
    Midi::Options m_options;
    Midi::Conversion m_conversion;
    QWidget* m_inner = nullptr;
    QVBoxLayout* m_tracks = nullptr;
    QLineEdit* m_name = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_stats = nullptr;
    QLabel* m_warnings = nullptr;
    SheetEditor* m_preview = nullptr;
    Button* m_cancel = nullptr;
};

// Import a .mid / .midi file in a window of its own (the view above).
class MidiImportDialog : public QDialog {
    Q_OBJECT
public:
    explicit MidiImportDialog(const QString& path, QWidget* parent = nullptr);
    bool loaded() const { return m_ok; }
    QString error() const { return m_error; }
    QString importedId() const { return m_view->importedId(); }
    bool loadAfter() const { return m_view->loadAfter(); }
    // Exposed for tests: change options and read the result without the UI.
    Midi::Options& options() { return m_view->options(); }
    void reconvert() { m_view->reconvert(); }
    const Midi::Conversion& conversion() const { return m_view->conversion(); }
    QString importSheet(const QString& name = {}) { return m_view->importSheet(name); }   // returns the new sheet id
    MidiImportView* view() const { return m_view; }

private:
    MidiImportView* m_view = nullptr;
    QString m_error;
    bool m_ok = false;
};
