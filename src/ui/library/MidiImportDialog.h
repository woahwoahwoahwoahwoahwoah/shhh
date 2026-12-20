#pragma once
#include "core/Midi.h"

#include <QDialog>

class QLineEdit;
class QLabel;
class QVBoxLayout;
class SheetEditor;
class Button;

namespace MidiImport {
Midi::Options savedOptions(const Midi::File& file);
QString makeSheet(const QString& name, const Midi::Conversion& conversion, int keys, QString* error);
}

class MidiImportView : public QWidget {
    Q_OBJECT
public:
    explicit MidiImportView(QWidget* parent = nullptr);
    bool load(const QString& path, QString* error = nullptr);
    void clear();
    bool loaded() const { return m_ok; }
    QString path() const { return m_path; }
    const Midi::File& file() const { return m_file; }
    QString summary() const;
    Midi::Options& options() { return m_options; }
    void reconvert();
    const Midi::Conversion& conversion() const { return m_conversion; }
    QString importSheet(const QString& name = {});
    QString importedId() const { return m_importedId; }
    bool loadAfter() const { return m_loadAfter; }
    void setCancelText(const QString& text);
    void setName(const QString& name);
signals:
    void imported(const QString& id, bool play);
    void cancelRequested();
    void converted();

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

class MidiImportDialog : public QDialog {
    Q_OBJECT
public:
    explicit MidiImportDialog(const QString& path, QWidget* parent = nullptr);
    bool loaded() const { return m_ok; }
    QString error() const { return m_error; }
    QString importedId() const { return m_view->importedId(); }
    bool loadAfter() const { return m_view->loadAfter(); }
    Midi::Options& options() { return m_view->options(); }
    void reconvert() { m_view->reconvert(); }
    const Midi::Conversion& conversion() const { return m_view->conversion(); }
    QString importSheet(const QString& name = {}) { return m_view->importSheet(name); }
    MidiImportView* view() const { return m_view; }

private:
    MidiImportView* m_view = nullptr;
    QString m_error;
    bool m_ok = false;
};
