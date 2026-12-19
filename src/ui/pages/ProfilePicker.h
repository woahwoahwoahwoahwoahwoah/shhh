#pragma once
#include <QDialog>
#include <QString>

struct PlaybackProfile;
class QVBoxLayout;
class QLabel;
class QAbstractButton;

class ProfilePicker : public QDialog {
    Q_OBJECT
public:
    explicit ProfilePicker(QWidget* parent = nullptr);
    QString selected() const { return m_selected; }
    void select(const QString& id);
    static QString summary(const PlaybackProfile& p);
    static QString purpose(const PlaybackProfile& p);
    static bool choose(QWidget* parent);
protected:
    void keyPressEvent(QKeyEvent* e) override;
private:
    void rebuild();
    void refreshActions();
    QString m_selected;
    QVBoxLayout* m_list = nullptr;
    QLabel* m_current = nullptr;
    QAbstractButton* m_use = nullptr;
    QAbstractButton* m_edit = nullptr;
};
