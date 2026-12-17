#include "SheetText.h"
#include "Notation.h"

#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <algorithm>

namespace SheetText {

namespace {
// Words that turn up around sheets and in sentences, never as notation of their own (three
// letters or more: shorter ones, like "to" or "in", are also two notes written together).
const QSet<QString>& commonWords() {
    static const QSet<QString> w = {
        "the", "and", "for", "you", "your", "with", "this", "that", "from", "have", "are", "was", "not", "but", "all", "can", "her",
        "his", "one", "our", "out", "they", "them", "what", "when", "who", "will", "just", "like", "love", "song", "piano", "sheet",
        "sheets", "music", "notes", "note", "easy", "hard", "medium", "version", "intro", "verse", "chorus", "bridge", "outro", "part",
        "tempo", "speed", "slow", "fast", "play", "played", "playing", "made", "credit", "credits", "arranged", "arrangement",
        "original", "level", "left", "right", "hand", "hands", "she", "him", "how", "why", "where", "there", "here", "about", "into",
        "only", "more", "some", "time", "very", "would", "could", "should", "been", "were", "which", "their", "then", "than", "also",
        "after", "before", "again", "repeat", "end", "start", "title", "composer", "bpm", "transcribed", "cover", "remix", "feat",
    };
    return w;
}

// Neighbors on a row of the keyboard: notation often runs along one (tyuio, asdf, zxcv), words don't.
bool adjacentKeys(QChar a, QChar b) {
    static const QStringList rows = {QStringLiteral("1234567890"), QStringLiteral("qwertyuiop"), QStringLiteral("asdfghjkl"), QStringLiteral("zxcvbnm")};
    const QChar x = a.toLower(), y = b.toLower();
    for (const QString& r : rows) {
        const int i = int(r.indexOf(x)), j = int(r.indexOf(y));
        if (i >= 0 && j >= 0 && std::abs(i - j) == 1) return true;
    }
    return false;
}

// Share of a letter run's neighboring pairs that are keys side by side.
double keyRunShare(const QString& token) {
    if (token.size() < 2) return 0;
    int n = 0;
    for (int i = 1; i < token.size(); ++i) n += adjacentKeys(token[i - 1], token[i]);
    return double(n) / (token.size() - 1);
}

bool capitalizedWord(const QString& token) {
    if (token.size() < 3 || !token[0].isUpper()) return false;
    for (int i = 1; i < token.size(); ++i) if (!token[i].isLower()) return false;
    return true;
}
} // namespace

bool isNotationLine(const QString& raw) {
    const QString line = raw.trimmed();
    if (line.isEmpty()) return false;
    int notes = 0, other = 0, nonSpace = 0, digits = 0;
    bool brackets = false, bars = false, dashes = false;
    for (const QChar c : line) {
        if (c.isSpace()) continue;
        ++nonSpace;
        if (Notation::isNote(c)) {
            ++notes;
            if (c.isDigit()) ++digits;
        } else if (c == u'[' || c == u']' || c == u'{' || c == u'}') brackets = true;
        else if (c == u'|') bars = true;
        else if (c == u'-') dashes = true;
        else ++other;
    }
    if (notes == 0) return false;
    // Punctuation and letters notation doesn't use, past a stray one: words.
    if (other * 100 > nonSpace * 15) return false;
    int score = 0;
    if (brackets) score += 3;
    if (bars) score += 2;
    if (dashes) score += 1;
    if (digits) score += 2;
    if (other) score -= 3;
    static const QRegularExpression split(QStringLiteral("[\\s|\\-]+"));
    const QStringList tokens = line.split(split, Qt::SkipEmptyParts);
    int shortTokens = 0, keyRuns = 0, words = 0, plain = 0, innerCaps = 0;
    for (QString t : tokens) {
        t.remove(QRegularExpression(QStringLiteral("[\\[\\]{}]")));
        if (t.isEmpty()) continue;
        if (t.size() <= 2) ++shortTokens;
        for (int i = 1; i < t.size(); ++i) if (t[i].isUpper()) { ++innerCaps; break; }
        bool letters = true;
        for (const QChar c : t) letters &= c.isLetter();
        if (!letters) continue;
        const QString lower = t.toLower();
        if (lower.size() >= 3 && commonWords().contains(lower)) { ++words; continue; }
        if (capitalizedWord(t) && t.size() >= 4) { ++words; continue; }
        if (t.size() >= 4) {
            if (keyRunShare(t) >= 0.5) ++keyRuns;
            else ++plain;
        }
    }
    if (tokens.size() >= 3 && shortTokens * 10 >= int(tokens.size()) * 6) score += 2;
    if (tokens.size() == 1 && tokens.first().size() <= 2) score += 2;   // a note or two on their own
    score += 2 * std::min(3, keyRuns);
    score += std::min(2, innerCaps);
    score -= 2 * std::min(4, words);
    score -= std::min(4, plain);
    return score >= 2;
}

Recognized recognize(const QString& dropped) {
    Recognized out;
    const QString all = dropped.trimmed();
    if (all.isEmpty()) { out.reason = QStringLiteral("Nothing was dropped"); return out; }

    // A shhh sheet file's contents.
    if (all.startsWith(u'{') && all.endsWith(u'}')) {
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(all.toUtf8(), &pe);
        if (pe.error == QJsonParseError::NoError && doc.isObject()) {
            const QJsonObject o = doc.object();
            if (o.value("format").toString() != QLatin1String("shhh-sheet")) {
                out.reason = QStringLiteral("That's data, but not a shhh sheet");
                return out;
            }
            if (o.value("version").toInt(0) > 1) { out.reason = QStringLiteral("That sheet was made by a newer shhh — update to use it"); return out; }
            if (!o.value("text").isString() || o.value("text").toString().trimmed().isEmpty()) {
                out.reason = QStringLiteral("That shhh sheet has no notes in it");
                return out;
            }
            out.kind = Recognized::ShhhSheet;
            out.sheet = o;
            out.name = o.value("name").toString().simplified().left(80);
            out.text = Notation::sanitize(o.value("text").toString());
            const Notation::Sheet parsed = Notation::parse(out.text);
            out.notes = int(parsed.events.size());
            out.errors = parsed.errorCount();
            if (out.notes == 0 && out.errors == 0) { out = Recognized{}; out.reason = QStringLiteral("That shhh sheet has no notes in it"); }
            return out;
        }
    }

    // Notation, perhaps with lines of words around it.
    const QStringList lines = all.split(QRegularExpression(QStringLiteral("\\r\\n|\\r|\\n")));
    QVector<bool> notation(lines.size(), false);
    int first = -1, last = -1, notationChars = 0, allChars = 0, noteChars = 0;
    for (int i = 0; i < lines.size(); ++i) {
        for (const QChar c : lines[i]) {
            if (c.isSpace()) continue;
            ++allChars;
            noteChars += Notation::isNote(c);
        }
        notation[i] = isNotationLine(lines[i]);
        if (!notation[i]) continue;
        if (first < 0) first = i;
        last = i;
        for (const QChar c : lines[i]) notationChars += !c.isSpace();
    }
    if (first < 0) {
        out.reason = noteChars == 0 ? QStringLiteral("There are no piano notes in that text")
                                    : QStringLiteral("That text reads as words, not as a piano sheet");
        return out;
    }
    // Mostly words, with a line or two that could be notes: not a sheet.
    if (notationChars * 10 < allChars * 3) {
        out.reason = QStringLiteral("That's mostly words — only a little of it could be notes");
        return out;
    }
    // The name: the first short line of words before the notes.
    for (int i = 0; i < first; ++i) {
        const QString l = lines[i].simplified();
        if (!l.isEmpty() && l.size() <= 80) { out.name = l; break; }
    }
    QStringList kept;
    for (int i = first; i <= last; ++i) {
        if (notation[i]) kept << lines[i];
        else if (lines[i].trimmed().isEmpty()) kept << QString();
        else ++out.linesLeftOut;
    }
    for (int i = 0; i < lines.size(); ++i)
        if ((i < first || i > last) && !lines[i].trimmed().isEmpty()) ++out.linesLeftOut;
    if (!out.name.isEmpty()) --out.linesLeftOut;   // the name isn't lost: it names the sheet
    out.text = Notation::sanitize(kept.join(u'\n'));
    const Notation::Sheet parsed = Notation::parse(out.text);
    out.notes = int(parsed.events.size());
    out.errors = parsed.errorCount();
    if (out.notes == 0) {
        out = Recognized{};
        out.reason = QStringLiteral("There are no playable notes in that text");
        return out;
    }
    out.kind = Recognized::Notation;
    return out;
}

} // namespace SheetText
