#pragma once
#include "ui/pages/Page.h"

#include <QJsonArray>
#include <functional>

class QLabel;
class QVBoxLayout;
class Button;
class Card;
class MidiImportView;

class MidiImporterPage : public Page {
    Q_OBJECT
public:
    MidiImporterPage();
    void activated() override;

    enum class View { Start, File };
    View view() const { return m_view; }
    bool openFile(const QString& path, QString* error = nullptr);
    void chooseFile();
    void closeFile();
    MidiImportView* importView() const { return m_import; }
    QString lastSheet() const { return m_lastSheet; }
    QStringList historySheets() const;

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
    Card* m_error = nullptr;
    QLabel* m_errorText = nullptr;
    Card* m_result = nullptr;
    QLabel* m_resultText = nullptr;
    MidiImportView* m_import = nullptr;
    QVBoxLayout* m_historyList = nullptr;
    Button* m_historyClear = nullptr;
    QString m_lastSheet, m_lastFile;
    std::function<void()> m_syncSettings;
};
