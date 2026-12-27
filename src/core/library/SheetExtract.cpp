#include "SheetExtract.h"
#include "core/Notation.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <array>
#include <bit>
#include <string>
#include <string_view>
#include <unordered_set>

namespace SheetExtract {

namespace {

struct ViewHash {
    using is_transparent = void;
    size_t operator()(std::u16string_view s) const { return std::hash<std::u16string_view>{}(s); }
};
using WordSet = std::unordered_set<std::u16string, ViewHash, std::equal_to<>>;

const WordSet& englishWords() {
    static const WordSet words = [] {
        const QString list = QStringLiteral(
            "the and you that was for are with his they this have from one had word but not what all were when your can said there use "
            "each which she how their will other about out many then them these some her would make like him into time has look two more write see "
            "number way could people than first been call who now find long down day did get come made may part over new sound take only little work "
            "know place year live back give most very after thing our just name good sentence man think say great where help through much before line "
            "right too mean old any same tell boy follow came want show also around form three small set put end does another well large must big even "
            "such because turn here why ask went men read need land different home move try kind hand picture again change off play spell air away animal "
            "house point page letter mother answer found study still learn should america world high every near add food between own below country plant "
            "last school father keep tree never start city earth eye light thought head under story saw left don few while along might close something "
            "seem next hard open example begin life always those both paper together got group often run important until children side feet car mile "
            "night walk white sea began grow took river four carry state once book hear stop without second later miss idea enough eat face watch far "
            "really almost let above girl sometimes mountain cut young talk soon list song being leave family it's its i'm im dont can't cant "
            "transpose transposed transposition repeat slow slowly fast faster tempo bpm intro outro verse chorus bridge ending opening part parts "
            "version full easy hard medium difficulty sheet sheets piano notes note credit credits made by arranged arrangement original "
            "link links video tutorial request requests please thanks thank enjoy hope board trello welcome info information here there check "
            "youtube musescore midi left right hand hands play played playing sustain pedal hold held loop again start end ver feat ft official "
            "theme music soundtrack ost game anime movie remix cover edit edited new old update updated hi hello hey lol yes no not my");
        WordSet s;
        for (const QString& w : list.split(QLatin1Char(' '), Qt::SkipEmptyParts)) s.insert(w.toStdU16String());
        return s;
    }();
    return words;
}

bool isNote(QChar c) {
    static const auto table = [] {
        std::array<bool, 128> t{};
        for (QChar k : Notation::layout())
            if (k.unicode() < 128) t[k.unicode()] = true;
        return t;
    }();
    return c.unicode() < 128 ? table[c.unicode()] : Notation::isNote(c);
}

bool isWord(QStringView token) {
    static const QString edges = QStringLiteral(".,:;!?'\"()");
    qsizetype a = 0, b = token.size();
    while (a < b && edges.contains(token[a])) ++a;
    while (b > a && edges.contains(token[b - 1])) --b;
    const QStringView w = token.mid(a, b - a);
    if (w.size() < 3) return false;
    if (w.startsWith(QLatin1String("transpos"), Qt::CaseInsensitive) || w.startsWith(QLatin1String("http"), Qt::CaseInsensitive) ||
        w.startsWith(QLatin1String("www"), Qt::CaseInsensitive))
        return true;
    if (w.size() > 24) return false;
    char16_t buf[24];
    for (qsizetype i = 0; i < w.size(); ++i) {
        const QChar c = w[i];
        if (!c.isLetter() && c != QLatin1Char('\'') && c != QLatin1Char(':')) return false;
        buf[i] = c.toLower().unicode();
    }
    const std::u16string_view lower(buf, size_t(w.size()));
    const auto& words = englishWords();
    if (words.find(lower) != words.end()) return true;
    for (std::u16string_view suffix : {u"s", u"es", u"ed", u"ing", u"ly"})
        if (lower.size() >= suffix.size() + 3 && lower.ends_with(suffix) && words.find(lower.substr(0, lower.size() - suffix.size())) != words.end())
            return true;
    return false;
}

bool wordy(const QString& line) {
    auto separator = [](QChar c) {
        return c.isSpace() || c == QLatin1Char('[') || c == QLatin1Char(']') || c == QLatin1Char('{') || c == QLatin1Char('}') ||
               c == QLatin1Char('|') || c == QLatin1Char('-');
    };
    int tokens = 0, words = 0;
    bool brackets = false;
    const qsizetype n = line.size();
    for (qsizetype i = 0; i < n;) {
        if (separator(line[i])) {
            const QChar c = line[i];
            brackets |= c == QLatin1Char('[') || c == QLatin1Char(']') || c == QLatin1Char('{') || c == QLatin1Char('}');
            ++i;
            continue;
        }
        qsizetype j = i;
        while (j < n && !separator(line[j])) ++j;
        ++tokens;
        if (j - i >= 3 && isWord(QStringView(line).mid(i, j - i)) && ++words >= 2) return true;
        i = j;
    }
    return words == 1 && tokens <= 4 && !brackets;
}

bool invisible(QChar c) {
    const ushort u = c.unicode();
    return (u >= 0x200B && u <= 0x200F) || u == 0x2060 || u == 0xFEFF || u == 0x00AD || u == 0x2061 || u == 0x2062 || u == 0x2063;
}

QChar substitute(QChar c) {
    switch (c.unicode()) {
    case 0x2731: case 0x2217: case 0x204E: return QLatin1Char('*');
    case 0x2013: case 0x2014: return QLatin1Char('-');
    case 0xFF5C: return QLatin1Char('|');
    case 0x3000: case 0x00A0: return QLatin1Char(' ');
    default: return c;
    }
}

struct Ch {
    QChar c;
    bool markup;
};

QVector<Ch> unescape(const QString& line) {
    QVector<Ch> out;
    out.reserve(line.size());
    const int n = int(line.size());
    for (int i = 0; i < n; ++i) {
        const QChar c = line[i];
        if (c == QLatin1Char('\\') && i + 1 < n) {
            const QChar next = line[i + 1];
            if (!next.isLetterOrNumber() && !next.isSpace()) {
                out.push_back({next, false});
                ++i;
            }
            continue;
        }
        if (c == QLatin1Char('\\')) continue;
        out.push_back({c, c == QLatin1Char('*') || c == QLatin1Char('_') || c == QLatin1Char('~') || c == QLatin1Char('`')});
    }
    return out;
}

QString notationText(const QVector<Ch>& in) {
    QVector<Ch> s;
    s.reserve(in.size());
    for (const Ch& x : in)
        if (!(x.markup && x.c != QLatin1Char('*'))) s.push_back(x);
    int a = 0;
    while (a < s.size() && s[a].markup) ++a;
    int b = int(s.size());
    while (b > a && s[b - 1].markup) --b;
    const int lead = a, trail = int(s.size()) - b;
    int from = 0, to = int(s.size());
    if (lead && trail) { from = a; to = b; }
    else if (lead >= 2) from = a;
    else if (trail >= 2) to = b;
    QString out;
    out.reserve(to - from);
    for (int i = from; i < to; ++i) out += s[i].c;
    return out;
}

QString plainText(const QVector<Ch>& in) {
    QString out;
    out.reserve(in.size());
    for (const Ch& x : in)
        if (!x.markup) out += x.c;
    return out;
}

enum class Kind { Blank, Rule, Transpose, Prose, Notation };

struct Line {
    Kind kind = Kind::Blank;
    QString text;
    int transpose = kNoTranspose;
};

int parseTranspose(const QString& line, bool* found) {
    static const QRegularExpression re(
        QStringLiteral("^(?:(?:no|without)\\s+trans\\w*|trans\\w*\\s*(?:by|of|is)?\\s*[:=]?\\s*(none|no|nothing|0|[+-]?\\s*\\d{1,2})"
                       "(?:\\s*(?:semitones?|st|keys?))?|([+-]\\s*\\d{1,2}))[.!]?$"),
        QRegularExpression::CaseInsensitiveOption);
    QString t = line;
    static const QString edges = QStringLiteral("*_ #>~");
    int a = 0, b = int(t.size());
    while (a < b && edges.contains(t[a])) ++a;
    while (b > a && edges.contains(t[b - 1])) --b;
    t = t.mid(a, b - a).trimmed();
    *found = false;
    if (t.isEmpty() || t.size() > 60) return kNoTranspose;
    if (t[0] != QLatin1Char('+') && t[0] != QLatin1Char('-') && !t.contains(QLatin1String("trans"), Qt::CaseInsensitive)) return kNoTranspose;
    const auto m = re.match(t);
    *found = m.hasMatch();
    if (!m.hasMatch()) return kNoTranspose;
    QString v = m.captured(1).isEmpty() ? m.captured(2) : m.captured(1);
    v.remove(QLatin1Char(' '));
    if (v.isEmpty() || v.compare(QLatin1String("none"), Qt::CaseInsensitive) == 0 || v.compare(QLatin1String("no"), Qt::CaseInsensitive) == 0 ||
        v.compare(QLatin1String("nothing"), Qt::CaseInsensitive) == 0)
        return 0;
    bool ok = false;
    const int n = v.toInt(&ok);
    return ok ? std::clamp(n, -48, 48) : kNoTranspose;
}

Line classify(const QString& raw, Result* r) {
    Line out;
    const QVector<Ch> chars = unescape(raw);
    const QString plain = plainText(chars).simplified();
    const QString marked = notationText(chars).trimmed();
    if (plain.isEmpty() && marked.isEmpty()) return out;
    bool wordish = false;
    for (QChar c : marked) wordish |= c.isLetterOrNumber();
    if (!wordish) {
        static const QRegularExpression rule(QStringLiteral("^\\s*([-_*=~\\x{2500}\\x{2501}\\x{2550}\\x{2022}\\x{00B7}.])(\\s*\\1){2,}\\s*$"));
        if (rule.match(raw.trimmed()).hasMatch() || rule.match(marked).hasMatch()) {
            out.kind = Kind::Rule;
            return out;
        }
    }
    bool isTranspose = false;
    const int transpose = parseTranspose(plain, &isTranspose);
    if (isTranspose) {
        out.kind = Kind::Transpose;
        out.text = plain;
        out.transpose = transpose;
        return out;
    }
    if (plain.startsWith(QLatin1Char('#'))) {
        out.kind = Kind::Prose;
        QString t = plain;
        while (t.startsWith(QLatin1Char('#'))) t.remove(0, 1);
        out.text = t.trimmed();
        if (out.text.isEmpty()) out.kind = Kind::Blank;
        return out;
    }
    QString t = marked;
    for (QChar& c : t) c = substitute(c);
    t = t.trimmed();
    int notes = 0, bad = 0, letters = 0;
    for (QChar c : t) {
        if (isNote(c)) ++notes;
        else if (!Notation::isDelimiter(c) && !c.isSpace() && c != QLatin1Char(')')) ++bad;
        if (c.isLetterOrNumber()) ++letters;
    }
    if (notes == 0) {
        if (letters == 0) return out;
        out.kind = Kind::Prose;
        out.text = plain;
        return out;
    }
    if (wordy(t)) {
        out.kind = Kind::Prose;
        out.text = plain;
        return out;
    }
    if (bad) {
        if (notes * 100 < (notes + bad) * 85) {
            out.kind = Kind::Prose;
            out.text = plain;
            return out;
        }
        QString kept;
        kept.reserve(t.size());
        for (QChar c : t)
            if (isNote(c) || Notation::isDelimiter(c) || c.isSpace() || c == QLatin1Char(')')) kept += c;
        t = kept.trimmed();
        r->dropped += bad;
    }
    static const QRegularExpression mention(QStringLiteral("^(@[^\\s\\[\\]{}]*?)\\s*\\](?=\\s|$)"));
    if (t.startsWith(QLatin1Char('@')) && mention.match(t).hasMatch()) {
        t.replace(mention, QStringLiteral("[\\1]"));
        ++r->repaired;
    }
    out.kind = Kind::Notation;
    out.text = t;
    return out;
}

QString parens(const QString& line, int* groups) {
    QString out = line;
    const int n = int(out.size());
    for (int i = 0; i < n;) {
        if (out[i] == QLatin1Char('(')) {
            int j = i + 1;
            while (j < n && !QStringLiteral("()[]{}").contains(out[j])) ++j;
            bool hasNote = false;
            for (int k = i + 1; k < j; ++k) hasNote |= isNote(out[k]);
            if (j < n && out[j] == QLatin1Char(')') && hasNote) {
                out[i] = QLatin1Char('[');
                out[j] = QLatin1Char(']');
                ++*groups;
                i = j + 1;
                continue;
            }
        }
        ++i;
    }
    return out;
}

QString cleanUp(const QString& s) {
    QString out;
    out.reserve(s.size());
    for (QChar c : s) {
        if (invisible(c) || c == QLatin1Char('\r')) continue;
        if (c == QChar(0x00A0)) c = QLatin1Char(' ');
        out += c;
    }
    return out;
}
}

namespace {
class Counter {
public:
    explicit Counter(const QString& text) : t(text), n(int(text.size())) {}
    void run(int* notesOut, int* errorsOut) {
        int i = 0;
        while (i < n) {
            const QChar c = t[i];
            if (c == u'#' && atLineStart(i)) {
                const int nl = int(t.indexOf(u'\n', i));
                i = nl < 0 ? n : nl + 1;
                continue;
            }
            if (filler(c)) { ++i; continue; }
            if (c == u'[') {
                int keys = 0;
                const int next = chord(i, &keys);
                if (next < 0) { ++i; continue; }
                notes += keys;
                i = next;
                continue;
            }
            if (c == u'{') { i = runGroup(i); continue; }
            if (c == u']' || c == u'}') { issue(true); ++i; continue; }
            if (isNote(c)) ++notes;
            else issue(false);
            ++i;
        }
        *notesOut = notes;
        *errorsOut = errors;
    }
private:
    static bool filler(QChar c) { return c.isSpace() || c == u'|' || c == u'-'; }
    void issue(bool error) {
        if (issues >= 200) return;
        ++issues;
        errors += error;
    }
    bool atLineStart(int i) const {
        for (int j = i - 1; j >= 0 && t[j] != u'\n'; --j)
            if (!t[j].isSpace()) return false;
        return true;
    }
    int chord(int open, int* keys) {
        quint64 mask = 0;
        int i = open + 1;
        for (; i < n; ++i) {
            const QChar c = t[i];
            if (c == u']') break;
            if (c == u'[' || c == u'{' || c == u'}') { issue(true); return -1; }
            if (filler(c)) continue;
            const int p = Notation::pitchOf(c);
            if (p >= 0) mask |= quint64(1) << p;
            else issue(false);
        }
        if (i >= n) { issue(true); return -1; }
        if (!mask) { issue(false); *keys = 0; return i + 1; }
        *keys = std::popcount(mask);
        return i + 1;
    }
    int runGroup(int open) {
        int count = 0;
        bool steps = false;
        int i = open + 1;
        while (i < n) {
            const QChar c = t[i];
            if (c == u'}') break;
            if (c == u'{') { issue(true); return open + 1; }
            if (c == u']') { issue(true); ++i; continue; }
            if (filler(c)) { ++i; continue; }
            if (c == u'[') {
                int keys = 0;
                const int next = chord(i, &keys);
                if (next < 0) { ++i; continue; }
                if (keys) { steps = true; count += keys; }
                i = next;
                continue;
            }
            if (isNote(c)) { steps = true; ++count; }
            else issue(false);
            ++i;
        }
        if (i >= n) { issue(true); return open + 1; }
        if (!steps) { issue(false); return i + 1; }
        notes += count;
        return i + 1;
    }
    const QString& t;
    const int n;
    int notes = 0, errors = 0, issues = 0;
};
}

void count(const QString& sheet, int* notes, int* errors) { Counter(sheet).run(notes, errors); }

QString cleanText(const QString& s) {
    QString t = cleanUp(s.normalized(QString::NormalizationForm_C));
    t.replace(QLatin1Char('\t'), QLatin1Char(' '));
    return t.simplified();
}

Result extract(const QString& description) {
    Result r;
    QString text = cleanUp(description.normalized(QString::NormalizationForm_C));
    static const QRegularExpression image(QStringLiteral("!\\[([^\\]\\n]*)\\]\\((https?://[^)\\s]+)[^)\\n]*\\)"));
    static const QRegularExpression link(QStringLiteral("\\[([^\\]\\n]*)\\]\\((https?://[^)\\s]+)[^)\\n]*\\)"));
    static const QRegularExpression url(QStringLiteral("https?://[^\\s)\\]>\"]+"));
    {
        QString rest;
        int at = 0;
        for (auto it = image.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            rest += text.mid(at, m.capturedStart() - at);
            rest += QLatin1Char(' ');
            if (!r.images.contains(m.captured(2))) r.images << m.captured(2);
            at = int(m.capturedEnd());
        }
        rest += text.mid(at);
        text = rest;
    }
    {
        QString rest;
        int at = 0;
        for (auto it = link.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            rest += text.mid(at, m.capturedStart() - at);
            rest += m.captured(1);
            if (!r.links.contains(m.captured(2))) r.links << m.captured(2);
            at = int(m.capturedEnd());
        }
        rest += text.mid(at);
        text = rest;
    }
    {
        QString rest;
        int at = 0;
        for (auto it = url.globalMatch(text); it.hasNext();) {
            const auto m = it.next();
            rest += text.mid(at, m.capturedStart() - at);
            rest += QLatin1Char(' ');
            QString u = m.captured(0);
            while (u.endsWith(QLatin1Char('.')) || u.endsWith(QLatin1Char(',')) || u.endsWith(QLatin1Char('*')) || u.endsWith(QLatin1Char('_')))
                u.chop(1);
            if (!r.links.contains(u) && !r.images.contains(u)) r.links << u;
            at = int(m.capturedEnd());
        }
        rest += text.mid(at);
        text = rest;
    }
    QStringList prose;
    QStringList out;
    QVector<bool> isNotation;
    for (const QString& raw : text.split(QLatin1Char('\n'))) {
        if (raw.trimmed().startsWith(QLatin1String("```"))) {
            out << QString();
            isNotation << false;
            continue;
        }
        const Line line = classify(raw, &r);
        switch (line.kind) {
        case Kind::Notation:
            out << line.text;
            isNotation << true;
            ++r.notationLines;
            break;
        case Kind::Transpose:
            if (r.transpose == kNoTranspose) r.transpose = line.transpose;
            prose << line.text;
            out << QString();
            isNotation << false;
            break;
        case Kind::Prose:
            prose << line.text;
            out << QString();
            isNotation << false;
            break;
        default:
            out << QString();
            isNotation << false;
        }
    }
    int closing = 0;
    for (int i = 0; i < out.size(); ++i)
        if (isNotation[i]) closing += int(out[i].count(QLatin1Char(')')));
    if (closing >= 3) {
        QStringList converted = out;
        int groups = 0;
        for (int i = 0; i < converted.size(); ++i)
            if (isNotation[i]) converted[i] = parens(converted[i], &groups);
        if (groups >= 3) {
            out = converted;
            r.parentheses = true;
        }
    }
    QStringList lines;
    for (int i = 0; i < out.size(); ++i) {
        QString l = out[i];
        if (isNotation[i]) {
            const int stray = int(l.count(QLatin1Char(')')));
            if (stray) {
                l.remove(QLatin1Char(')'));
                r.dropped += stray;
                l = l.trimmed();
            }
        }
        if (l.isEmpty() && (lines.isEmpty() || lines.last().isEmpty())) continue;
        lines << l;
    }
    while (!lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
    r.sheet = lines.join(QLatin1Char('\n'));
    QStringList keptProse;
    int size = 0;
    for (const QString& p : prose) {
        if (p.isEmpty()) continue;
        if (size + p.size() > 4000) break;
        keptProse << p;
        size += int(p.size()) + 1;
    }
    r.prose = keptProse.join(QLatin1Char('\n'));
    if (!r.sheet.isEmpty()) {
        count(r.sheet, &r.notes, &r.errors);
        if (r.errors) {
            const Notation::Sheet parsed = Notation::parse(r.sheet);
            for (const Notation::Issue& issue : parsed.issues)
                if (issue.severity == Notation::Issue::Error) {
                    r.firstError = QStringLiteral("Line %1: %2").arg(issue.line).arg(issue.message);
                    break;
                }
        }
    }
    return r;
}

Format formatOf(const Result& r, bool hasImageAttachment) {
    if (r.playable()) return Format::Text;
    if (r.notes >= kMinNotes && r.notationLines > 0 && r.errors > 0) return Format::Problem;
    if (!r.images.isEmpty() || hasImageAttachment) return Format::Image;
    if (!r.prose.trimmed().isEmpty() || !r.links.isEmpty() || r.notes > 0) return Format::Info;
    return Format::Empty;
}

QString cleanTitle(const QString& name, const Result& r) {
    QString t = cleanText(name);
    static const QString edges = QStringLiteral("*_~`#> ");
    int a = 0, b = int(t.size());
    while (a < b && edges.contains(t[a])) ++a;
    while (b > a && edges.contains(t[b - 1])) --b;
    t = t.mid(a, b - a).trimmed();
    bool meaningful = false;
    for (QChar c : t) meaningful |= c.isLetterOrNumber();
    if (!meaningful) {
        const QString first = r.prose.section(QLatin1Char('\n'), 0, 0).trimmed();
        t = first.isEmpty() ? QString() : first.left(80);
    }
    if (t.size() > 140) t = t.left(139) + QChar(0x2026);
    return t;
}

QString transposeText(int transpose) {
    if (transpose == kNoTranspose) return {};
    if (transpose == 0) return QStringLiteral("No transpose");
    return QStringLiteral("Transpose %1%2").arg(transpose > 0 ? QStringLiteral("+") : QStringLiteral("\u2212")).arg(std::abs(transpose));
}

const QStringList& categories() {
    static const QStringList c = {QStringLiteral("Classical"), QStringLiteral("Anime"), QStringLiteral("Video Games"),
                                  QStringLiteral("Movies & TV"), QStringLiteral("Pop"), QStringLiteral("Traditional"),
                                  QStringLiteral("Other"), QStringLiteral("Uncategorized")};
    return c;
}

int uncategorized() { return int(categories().size()) - 1; }

QString fold(const QString& s) {
    const QString d = s.normalized(QString::NormalizationForm_KD);
    QString out;
    out.reserve(d.size() + 2);
    out += QLatin1Char(' ');
    bool space = true;
    for (QChar c : d) {
        const auto cat = c.category();
        if (cat == QChar::Mark_NonSpacing || cat == QChar::Mark_SpacingCombining || cat == QChar::Mark_Enclosing) continue;
        if (invisible(c)) continue;
        const QChar l = c.toLower();
        const bool keep = l.isLetterOrNumber() || l == QLatin1Char('&') || l == QLatin1Char(';') || l == QLatin1Char(':') ||
                          l == QLatin1Char('\'') || l == QLatin1Char('.') || l == QLatin1Char('+');
        if (keep) {
            out += l;
            space = false;
        } else if (!space) {
            out += QLatin1Char(' ');
            space = true;
        }
    }
    if (!space) out += QLatin1Char(' ');
    return out;
}

namespace {
struct Term {
    QString text;
    int category;
};

struct Terms {
    QHash<QString, QVector<Term>> byFirstWord;
};

const Terms& terms() {
    static const Terms t = [] {
        const QStringList raw = {
            QStringLiteral(
                "classical classic classics baroque romantic composer composers bach beethoven mozart chopin liszt debussy satie schubert schumann "
                "tchaikovsky rachmaninoff rachmaninov vivaldi handel haydn brahms grieg mendelssohn dvorak ravel prokofiev scriabin mussorgsky "
                "paganini pachelbel clementi czerny burgmuller kapustin godowsky alkan saint-saens strauss wagner verdi puccini rossini bizet "
                "offenbach elgar holst einaudi albeniz granados faure massenet borodin rimsky-korsakov shostakovich stravinsky bartok janacek "
                "scarlatti telemann purcell corelli moszkowski balakirev medtner lyapunov busoni sorabji ligeti messiaen gershwin opus op. bwv kv "
                "hwv sonata sonatas sonatina concerto concertos symphony symphonies etude etudes nocturne nocturnes prelude preludes fugue fugues "
                "waltz waltzes valse mazurka mazurkas polonaise ballade ballades scherzo impromptu impromptus rhapsody toccata partita minuet "
                "menuet requiem gymnopedie gnossienne bagatelle barcarolle berceuse rondo allegro andante adagio largo presto lento moderato vivace"),
            QStringLiteral(
                "anime animes animenz theishter opening openings ending endings naruto boruto one-piece attack-on-titan shingeki demon-slayer "
                "kimetsu jujutsu your-lie-in-april shigatsu tokyo-ghoul death-note sword-art-online fullmetal evangelion ghibli spirited-away "
                "totoro howl's kimi-no-na-wa your-name weathering-with-you violet-evergarden chainsaw-man spy-x-family oshi-no-ko bocchi haikyuu "
                "my-hero-academia boku-no-hero hunter-x-hunter jojo dragon-ball bleach code-geass steins;gate re:zero konosuba k-on madoka "
                "angel-beats clannad toradora anohana nisekoi promised-neverland mob-psycho one-punch-man vinland frieren blue-lock kaguya "
                "cowboy-bebop gintama fairy-tail black-clover berserk haruhi lucky-star elfen-lied made-in-abyss mushoku sao aot jjk mha hxh csm"),
            QStringLiteral(
                "game games gaming videogame videogames video-game video-games vgm undertale deltarune minecraft c418 zelda mario kirby sonic metroid "
                "final-fantasy kingdom-hearts genshin honkai hollow-knight celeste terraria touhou deemo cytus osu omori fnaf five-nights halo skyrim "
                "elder-scrolls portal half-life tetris megalovania toby-fox castlevania persona nier chrono-trigger earthbound animal-crossing "
                "splatoon smash-bros roblox doki-doki cuphead hades stardew rhythm-heaven geometry-dash fnf friday-night-funkin blue-archive "
                "arknights project-sekai cave-story overwatch league-of-legends valorant fortnite among-us witcher dark-souls elden-ring bloodborne "
                "metal-gear street-fighter tekken xenoblade fire-emblem octopath pokemon phigros arcaea sekai lanota mother3 yume-nikki rain-world ori pikmin donkey-kong"),
            QStringLiteral(
                "movie movies film films cinema tv television sitcom disney pixar dreamworks harry-potter star-wars pirates-of-the-caribbean "
                "lord-of-the-rings hobbit interstellar inception hans-zimmer john-williams howard-shore titanic frozen moana encanto la-la-land "
                "greatest-showman game-of-thrones stranger-things simpsons spongebob gravity-falls adventure-time steven-universe marvel avengers "
                "jurassic-park james-bond mission-impossible godfather schindler forrest-gump amelie requiem-for-a-dream twilight hunger-games "
                "wednesday squid-game breaking-bad sherlock doctor-who westworld cartoon cartoons netflix soundtrack soundtracks"),
            QStringLiteral(
                "pop modern popular kpop k-pop jpop j-pop rock metal rap hip-hop hiphop edm electronic dubstep house r&b rnb indie alternative "
                "taylor-swift billie-eilish ed-sheeran ariana-grande bruno-mars the-weeknd dua-lipa justin-bieber olivia-rodrigo harry-styles "
                "coldplay imagine-dragons maroon adele lady-gaga katy-perry rihanna sia shawn-mendes camila-cabello alan-walker marshmello avicii "
                "kygo bts blackpink twice yoasobi kenshi-yonezu eminem drake post-malone lil-nas doja-cat lana-del-rey michael-jackson queen beatles "
                "elton-john abba linkin-park green-day nirvana radiohead arctic-monkeys tame-impala the-neighbourhood cigarettes-after-sex mitski radwimps"),
            QStringLiteral(
                "traditional folk folksong folksongs hymn hymns carol carols christmas xmas nursery anthem anthems happy-birthday jingle-bells "
                "silent-night twinkle greensleeves amazing-grace auld-lang-syne danny-boy scarborough-fair sakura-sakura irish celtic gospel "
                "patriotic spiritual"),
            QStringLiteral(
                "jazz ragtime rag rags blues swing bossa stride boogie meme memes vocaloid miku hatsune original originals composition compositions "
                "improvisation improv black-midi lofi lo-fi new-age newage ambient"),
        };
        Terms out;
        for (int category = 0; category < raw.size(); ++category) {
            for (QString term : raw[category].split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                term.replace(QLatin1Char('-'), QLatin1Char(' '));
                out.byFirstWord[term.section(QLatin1Char(' '), 0, 0)].push_back({QLatin1Char(' ') + term + QLatin1Char(' '), category});
            }
        }
        return out;
    }();
    return t;
}

int mentions(const QString& folded) {
    const Terms& t = terms();
    int found = 0;
    const qsizetype n = folded.size();
    for (qsizetype i = 0; i + 1 < n; ++i) {
        if (folded[i] != QLatin1Char(' ')) continue;
        qsizetype j = i + 1;
        while (j < n && folded[j] != QLatin1Char(' ')) ++j;
        if (j > i + 1) {
            const auto it = t.byFirstWord.constFind(folded.mid(i + 1, j - i - 1));
            if (it != t.byFirstWord.constEnd())
                for (const Term& term : it.value())
                    if (QStringView(folded).mid(i).startsWith(term.text)) found |= 1 << term.category;
        }
        i = j - 1;
    }
    return found;
}
}

int categorize(const QString& title, const QString& list, const QStringList& labels, const QString& board, const QString& prose) {
    const int inList = mentions(fold(list)), inLabels = mentions(fold(labels.join(QLatin1Char(' ')))), inTitle = mentions(fold(title)),
              inBoard = mentions(fold(board)), inProse = mentions(fold(prose.left(300)));
    int best = 0, bestCategory = uncategorized(), tied = 0;
    for (int c = 0; c < uncategorized(); ++c) {
        auto has = [c](int mask) { return (mask >> c) & 1; };
        const int score = 3 * has(inList) + 3 * has(inLabels) + 2 * has(inTitle) + has(inBoard) + has(inProse);
        if (score > best) {
            best = score;
            bestCategory = c;
            tied = 0;
        } else if (score == best && score > 0) {
            ++tied;
        }
    }
    if (best < 2 || tied) return uncategorized();
    return bestCategory;
}

quint64 hash(const QString& s) {
    quint64 h = 1469598103934665603ULL;
    for (QChar c : s) {
        h ^= c.unicode();
        h *= 1099511628211ULL;
    }
    return h;
}

quint64 fingerprint(const QString& sheet, int transpose) {
    quint64 h = 1469598103934665603ULL;
    int notes = 0;
    for (QChar c : sheet) {
        const bool note = isNote(c);
        if (!note && c != QLatin1Char('[') && c != QLatin1Char(']') && c != QLatin1Char('{') && c != QLatin1Char('}')) continue;
        notes += note;
        h ^= c.unicode();
        h *= 1099511628211ULL;
    }
    if (notes < kMinNotes) return 0;
    h ^= quint64(transpose + 1000);
    h *= 1099511628211ULL;
    return h ? h : 1;
}

quint64 titleKey(const QString& title) {
    static const QRegularExpression brackets(QStringLiteral("\\([^)]*\\)|\\[[^\\]]*\\]|\\x{3010}[^\\x{3011}]*\\x{3011}"));
    static const QSet<QString> skip = {
        QStringLiteral("piano"), QStringLiteral("sheet"), QStringLiteral("sheets"), QStringLiteral("version"), QStringLiteral("ver"),
        QStringLiteral("ver."), QStringLiteral("easy"), QStringLiteral("hard"), QStringLiteral("full"), QStringLiteral("short"),
        QStringLiteral("arrangement"), QStringLiteral("arr"), QStringLiteral("arr."), QStringLiteral("by"), QStringLiteral("ost"),
        QStringLiteral("the"), QStringLiteral("a"), QStringLiteral("an"), QStringLiteral("of"), QStringLiteral("and"), QStringLiteral("ft"),
        QStringLiteral("ft."), QStringLiteral("feat"), QStringLiteral("feat."), QStringLiteral("theme"), QStringLiteral("cover"),
        QStringLiteral("remix"), QStringLiteral("part"), QStringLiteral("pt"), QStringLiteral("pt."), QStringLiteral("original"),
        QStringLiteral("intro"), QStringLiteral("virtual")};
    static const QRegularExpression numbered(QStringLiteral("^v\\d+$"));
    QString t = title;
    t.remove(brackets);
    QStringList words;
    for (const QString& w : fold(t).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (skip.contains(w) || numbered.match(w).hasMatch()) continue;
        words << w;
    }
    if (words.isEmpty()) return 0;
    words.sort();
    words.removeDuplicates();
    return hash(words.join(QLatin1Char(' ')));
}

}

SearchTerms::SearchTerms(const QString& text) {
    for (const QString& t : SheetExtract::fold(text).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        const QByteArray word = t.toUtf8();
        m_words << word;
        m_starts << ' ' + word;
        m_joined += word + ' ';
    }
}

int SearchTerms::score(const QByteArray& hay, bool* all) const {
    qsizetype bar = hay.indexOf('|');
    if (bar < 0) bar = hay.size();
    int score = 0;
    for (int i = 0; i < m_words.size(); ++i) {
        const qsizetype at = hay.indexOf(m_words[i]);
        if (at < 0) {
            *all = false;
            return 0;
        }
        if (at >= bar) {
            score += hay.indexOf(m_starts[i], bar) >= 0 ? 6 : 4;
            continue;
        }
        const qsizetype word = hay.indexOf(m_starts[i]);
        if (word == 0) score += 40;
        else if (word >= 0 && word < bar) score += 30;
        else score += 18;
    }
    if (bar == m_joined.size() && hay.startsWith(m_joined)) score += 60;
    *all = true;
    return score;
}
