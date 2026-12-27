#pragma once
#include <QString>
#include <QStringList>

class SearchTerms {
public:
    explicit SearchTerms(const QString& text);
    bool empty() const { return m_words.isEmpty(); }
    int score(const QByteArray& haystack, bool* all) const;
private:
    QList<QByteArray> m_words, m_starts;
    QByteArray m_joined = " ";
};

namespace SheetExtract {

enum class Format : quint8 { Text = 0, Problem = 1, Image = 2, Info = 3, Empty = 4 };
constexpr int kNoTranspose = 99;
constexpr int kMinNotes = 16;

struct Result {
    QString sheet;
    QString prose;
    int transpose = kNoTranspose;
    int notes = 0;
    int notationLines = 0;
    int errors = 0;
    QString firstError;
    bool parentheses = false;
    int repaired = 0;
    int dropped = 0;
    QStringList images;
    QStringList links;
    bool playable() const { return notes >= kMinNotes && notationLines > 0 && errors == 0; }
};

Result extract(const QString& description);
void count(const QString& sheet, int* notes, int* errors);
Format formatOf(const Result& r, bool hasImageAttachment);

QString cleanText(const QString& s);
QString cleanTitle(const QString& name, const Result& r);
QString transposeText(int transpose);

const QStringList& categories();
int uncategorized();
int categorize(const QString& title, const QString& list, const QStringList& labels, const QString& board, const QString& prose);

QString fold(const QString& s);
quint64 hash(const QString& s);
quint64 fingerprint(const QString& sheet, int transpose);
quint64 titleKey(const QString& title);

}
