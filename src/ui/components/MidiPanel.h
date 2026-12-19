#pragma once
#include <QDialog>
#include <QStringList>
#include <QTimer>
#include <QWidget>

class Dropdown;
class Button;
class CheckBox;
class IconButton;
class QLabel;
class QLineEdit;
class QVBoxLayout;
class SegmentedControl;
class Tag;

class MidiPanel : public QWidget {
    Q_OBJECT
public:
    explicit MidiPanel(const QString& objectPrefix, QWidget* parent = nullptr);
private:
    void sync();
    void flash(Tag* tag);
    QString m_prefix;
    QStringList m_inNames, m_outNames;
    Dropdown* m_in = nullptr;
    Dropdown* m_out = nullptr;
    Button* m_inConnect = nullptr;
    Button* m_outConnect = nullptr;
    Tag* m_inState = nullptr;
    Tag* m_outState = nullptr;
    QLabel* m_inNote = nullptr;
    QLabel* m_outNote = nullptr;
    CheckBox* m_bridge = nullptr;
    QLabel* m_bridgeNote = nullptr;
    QTimer m_bridgeHide;
};

class VirtualMidiDialog : public QDialog {
    Q_OBJECT
public:
    explicit VirtualMidiDialog(QWidget* parent = nullptr);
    static void open(QWidget* parent);
private:
    void rebuild();
    QVBoxLayout* m_list = nullptr;
    QLabel* m_driver = nullptr;
    QLineEdit* m_name = nullptr;
    Button* m_create = nullptr;
    Button* m_get = nullptr;
    QLabel* m_error = nullptr;
};
