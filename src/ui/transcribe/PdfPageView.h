#pragma once
#include <QColor>
#include <QImage>
#include <QRectF>
#include <QTimer>
#include <QVector>
#include <QWidget>
#include <memory>

class QLabel;
class QScrollArea;
class IconButton;
class Toggle;
namespace Transcribe { class PdfFile; }

class PdfPageView : public QWidget {
    Q_OBJECT
public:
    struct Mark {
        int id = 0;
        int page = -1;
        QRectF box;
        QColor color;
        bool doubtful = false;
    };

    explicit PdfPageView(QWidget* parent = nullptr);
    ~PdfPageView() override;

    bool openPdf(const QString& path, QString* error);
    void closePdf();
    bool isOpen() const;
    QString path() const { return m_path; }
    int pageCount() const;
    int page() const { return m_page; }
    void setPage(int page);
    void setZoom(double zoom);
    double zoom() const { return m_zoom; }
    void setMarks(const QVector<Mark>& marks);
    void setSelected(int id);
    int selected() const { return m_selected; }
    void setMarksVisible(bool on);
    bool marksVisible() const { return m_showMarks; }
    void setMessage(const QString& text);
    bool rendered() const { return !m_image.isNull(); }

signals:
    void markClicked(int id);
    void pageChanged(int page, int count);

protected:
    void resizeEvent(QResizeEvent*) override;

private:
    class Canvas;
    friend class Canvas;
    void requestRender();
    void render();
    void layoutCanvas();
    void updateBar();
    void showSelected();

    std::shared_ptr<Transcribe::PdfFile> m_pdf;
    QString m_path, m_message;
    int m_page = 0;
    double m_zoom = 1.0;
    QVector<Mark> m_marks;
    int m_selected = 0;
    bool m_showMarks = true;
    QImage m_image;
    int m_imagePage = -1;
    int m_generation = 0;
    bool m_rendering = false, m_again = false;
    QTimer m_debounce;

    QScrollArea* m_scroll;
    Canvas* m_canvas;
    QLabel* m_pageLabel;
    QLabel* m_zoomLabel;
    IconButton* m_prev;
    IconButton* m_next;
    IconButton* m_zoomOut;
    IconButton* m_zoomIn;
    IconButton* m_fit;
    Toggle* m_marksToggle;
};
