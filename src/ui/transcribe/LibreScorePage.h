#pragma once
#include "ScoreImportView.h"
#include "ui/pages/Page.h"

class QLabel;
class Card;
class ImportHistory;

class LibreScorePage : public Page {
    Q_OBJECT
public:
    LibreScorePage();
    void activated() override;

    enum class View { Start, File };
    View view() const { return m_view; }
    void openFile(const QString& path);
    void chooseFile();
    void closeFile();
    ScoreImportView* importView() const { return m_import; }
    QString lastSheet() const { return m_lastSheet; }
    QStringList historySheets() const;

protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    QWidget* buildStart();
    void showView(View v);
    void saved(const QString& id, bool play);
    void refreshResult();

    View m_view = View::Start;
    QWidget* m_start = nullptr;
    QWidget* m_file = nullptr;
    QWidget* m_drop = nullptr;
    Card* m_result = nullptr;
    QLabel* m_resultText = nullptr;
    ImportHistory* m_history = nullptr;
    ScoreImportView* m_import = nullptr;
    QString m_lastSheet, m_lastFile;
};
