#pragma once
#include <QColor>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <algorithm>

class QSettings;

struct PianoLook {
    enum Style { Matching, Night, Letters };
    static constexpr int kStyles = 3;
    enum NoteColors { ViewerColors, BySyntax, ByPitch, OneColor };
    enum Motion { Falling, Ascending };
    enum Bloom { NoBloom, SubtleBloom, StrongBloom };
    enum LightColors { NoteLight, OwnLight };
    enum BeamFade { NoFade, QuickFade, SmoothFade };
    enum SparkCount { FewSparks, SomeSparks, ManySparks };
    enum Names { KeyToPress, NoteName, BothNames };
    enum Place { AtFront, InMiddle };
    enum LabelFont { SheetFont, PlainFont };
    enum Weight { Regular, Medium, Semibold, Bold };
    enum KeyStyle { Realistic, Flat, Glass, Neon, Minimal };
    enum KeyColors { ThemeKeys, Classic, Dark };
    enum KeyHold { NoteLength, KeyDown };

    int style = Matching;

    int noteColors = ViewerColors;
    QColor noteColor;
    QColor background;
    int noteWidth = 100;
    int noteCorners = 24;
    bool glow = false;
    int glowIntensity = 20;
    int bloom = NoBloom;
    bool fadeIn = true;
    int fadeInMs = 180;
    int motion = Falling;
    int fallSpeed = 100;

    bool noteLabels = false;
    int noteLabelNames = KeyToPress;
    int noteLabelPlace = AtFront;
    int noteLabelFont = SheetFont;
    int noteLabelWeight = Semibold;
    int noteLabelSize = 100;
    QColor noteLabelColor;

    bool line = true;
    QColor lineColor;
    int lineBrightness = 20;
    int lineThickness = 1;
    bool sparks = false;
    int sparkIntensity = 30;
    int sparkCount = FewSparks;

    bool keyLight = true;
    int lightColors = NoteLight;
    QColor lightColor;
    bool beams = true;
    int beamIntensity = 35;
    int beamHeight = 40;
    int beamFade = SmoothFade;

    int keyStyle = Realistic;
    int keyColors = ThemeKeys;
    QColor whiteKeys;
    QColor blackKeys;
    int keyRoundness = 100;
    int keyOpacity = 100;
    int keySize = 100;
    int pressDepth = 100;
    int releaseMs = 150;
    int keyHold = NoteLength;

    bool octaveLabels = true;
    bool soundingLabels = true;
    bool otherLabels = false;
    int keyLabelNames = KeyToPress;
    bool noteStrip = false;

    bool operator==(const PianoLook&) const = default;

    static PianoLook defaults(int style);
    static PianoLook read(const QSettings& s, int style);
    void write(QSettings& s) const;
    static PianoLook fromOldSettings(const QSettings& s);
    static const PianoLook& current();

    static QStringList styleNames() { return {QStringLiteral("Matching Colors"), QStringLiteral("Night"), QStringLiteral("Letters on Notes")}; }
    static QString styleKey(int style);
    static int styleFrom(const QString& key);
    static QStringList keyStyleNames() { return {"Realistic", "Flat", "Glass", "Neon", "Minimal"}; }
    static QStringList keyStyleDescriptions();
};

class PianoLooks : public QObject {
    Q_OBJECT
public:
    static PianoLooks& instance();
    const PianoLook& look(int style) const { return m_looks[std::clamp(style, 0, PianoLook::kStyles - 1)]; }
    const PianoLook& current() const { return look(m_chosen); }
    int chosen() const { return m_chosen; }
    void choose(int style);
    void set(const PianoLook& look);
    void reset(int style);
    bool isDefault(int style) const { return look(style) == PianoLook::defaults(style); }
    void reload();
    void flush();
signals:
    void changed();
private:
    PianoLooks();
    PianoLook m_looks[PianoLook::kStyles];
    int m_chosen = PianoLook::Matching;
    bool m_unsaved[PianoLook::kStyles] = {};
    QTimer m_save;
};
