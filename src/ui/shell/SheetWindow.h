#pragma once
#include <QTimer>
#include <QWidget>
#include <functional>

class QLineEdit;
class QLabel;
class SheetEditor;
class SaveIndicator;
class StarButton;
class Tag;
class Button;

class SheetWindow : public QWidget {
    Q_OBJECT
public:
    explicit SheetWindow(const QString& sheetId);
    ~SheetWindow() override;
    QString sheetId() const { return m_id; }
    bool editing() const { return m_editing; }
    bool isDirty() const;
    bool beginEdit();
    bool save();
    void cancel();
    SheetEditor* editor() const { return m_editor; }
    std::function<int()> askOnClose;

protected:
    void closeEvent(QCloseEvent* e) override;
    void showEvent(QShowEvent* e) override;

private:
    void sync();
    void setEditing(bool on);
    void autoSave();
    void refreshStatus();
    QString m_id;
    QLineEdit* m_name;
    SheetEditor* m_editor;
    QLabel* m_status;
    QLabel* m_lock;
    SaveIndicator* m_saveState;
    StarButton* m_star;
    Tag* m_mode;
    QWidget* m_view;
    QWidget* m_edit;
    QString m_baseText, m_baseName;
    bool m_editing = false;
    bool m_loading = false;
    QTimer m_autoSave;
    QTimer m_recovery;
};
