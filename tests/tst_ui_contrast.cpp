// Every colour pair that carries words, an icon or the focus ring in Radiobird, in both themes,
// against WCAG 2.2 AA: words 4.5:1 (3:1 for large words), icons, edges and the ring 3:1. The
// design system's pairs come from its tokens for Radiobird's colour and mood; the station
// pictures and style tiles are Radiobird's own and are measured as they are painted.
// RADIOBIRD_CONTRAST_TABLE=<file> writes the whole table there as Markdown.
#include "tk/ui/style.h"
#include "tk/ui/tokens.h"
#include "ui/look.h"
#include "ui/model/station.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_art.h"

#include <QApplication>
#include <QFile>
#include <QImage>
#include <QTest>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;
using namespace radiobird::ui;
using tk::ui::contrast;
using tk::ui::over;

namespace {

struct Pair
{
    QString theme;
    QString what;
    QColor fore;
    QColor back;
    double needed;
    [[nodiscard]] double ratio() const { return contrast(fore, back); }
    [[nodiscard]] bool passes() const { return ratio() >= needed; }
};

QColor solid(const QColor& c, const QColor& under)
{
    return c.alpha() == 255 ? c : over(c, under);
}

QList<Pair> tokenPairs(const tk::ui::Tokens& t, const QString& theme)
{
    QList<Pair> out;
    const auto add = [&](const QString& what, const QColor& fore, const QColor& back, double needed) {
        out.append({theme, what, solid(fore, back), back, needed});
    };
    const QColor wash = t.washTop.isValid() ? t.washTop : t.bg;
    const std::pair<QString, QColor> grounds[] = {
        {u"page"_s, t.bg},          {u"page title wash"_s, wash}, {u"playing bar"_s, t.bar},
        {u"panel"_s, t.panel},      {u"sheet, menu"_s, t.elevated}, {u"Settings side"_s, t.sheetSide},
        {u"field"_s, t.input},      {u"row under the pointer"_s, over(t.hover, t.bg)},
        {u"playing row"_s, over(t.accentSoft, t.bg)}};
    for (const auto& [name, back] : grounds) {
        add(u"text words on "_s + name, t.text, back, 4.5);
        add(u"muted words on "_s + name, t.muted, back, 4.5);
        // Radiobird draws faint only as an icon (the grip); the design system's fields write
        // their hints in it on the solid grounds.
        const bool solidGround = back == t.bg || back == t.bar || back == t.panel || back == t.elevated ||
                                 back == t.sheetSide || back == t.input;
        if (solidGround) {
            add(u"faint words (a field's hint) on "_s + name, t.faint, back, 4.5);
        }
        add(u"faint icon (the grip) on "_s + name, t.faint, back, 3.0);
        add(u"muted icon on "_s + name, t.muted, back, 3.0);
        add(u"focus ring on "_s + name, t.focus, back, 3.0);
    }
    for (const auto& [name, back] : {std::pair{u"page"_s, t.bg}, std::pair{u"playing bar"_s, t.bar},
                                     std::pair{u"panel"_s, t.panel}, std::pair{u"sheet, menu"_s, t.elevated},
                                     std::pair{u"page title wash"_s, wash}}) {
        add(u"accent words (Show all, links) on "_s + name, t.accent, back, 4.5);
        add(u"accent icon (heart, playing) on "_s + name, t.accent, back, 3.0);
        add(u"danger words (recording) on "_s + name, t.danger, back, 4.5);
        add(u"link on "_s + name, t.link, back, 4.5);
    }
    add(u"accent words on the chosen rail place"_s, t.accent, over(t.accentSoft, t.bar), 4.5);
    add(u"text on the chosen rail place"_s, t.text, over(t.accentSoft, t.bar), 4.5);
    add(u"words on the main button"_s, t.accentText, t.accentStrong, 4.5);
    add(u"words on the main button under the pointer"_s, t.accentText, t.accentHover, 4.5);
    add(u"words on the main button pressed"_s, t.accentText, t.accentPressed, 4.5);
    add(u"field edge on its sheet"_s, t.outline, t.elevated, 3.0);
    add(u"field edge on the page"_s, t.outline, t.bg, 3.0);
    add(u"switch off on its sheet"_s, t.outline, t.elevated, 3.0);
    // A slider's value is its handle and its played part (the accent, above); the track behind
    // them is decoration.
    for (const auto& [name, fore, soft] :
         {std::tuple{u"success"_s, t.success, t.successSoft}, std::tuple{u"warning"_s, t.warning, t.warningSoft},
          std::tuple{u"danger"_s, t.danger, t.dangerSoft}, std::tuple{u"info"_s, t.info, t.infoSoft}}) {
        add(name + u" words on the page"_s, fore, t.bg, 4.5);
        add(u"text in a "_s + name + u" note"_s, t.text, solid(soft, t.bg), 4.5);
    }
    return out;
}

/// The colour painted at `at` in `widget`, grabbed.
QColor paintedAt(QWidget* widget, QPointF at)
{
    const QImage shot = widget->grab().toImage();
    const qreal ratio = shot.devicePixelRatio();
    return shot.pixelColor(qRound(at.x() * ratio), qRound(at.y() * ratio));
}

} // namespace

class TstUiContrast : public QObject
{
    Q_OBJECT

private:
    QList<Pair> m_all;

    void writeTable()
    {
        const QString path = qEnvironmentVariable("RADIOBIRD_CONTRAST_TABLE");
        if (path.isEmpty()) {
            return;
        }
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QString md = u"| Theme | What | Fore | Back | Ratio | Needs | |\n|---|---|---|---|---|---|---|\n"_s;
        for (const Pair& p : std::as_const(m_all)) {
            md += u"| %1 | %2 | %3 | %4 | %5 | %6 | %7 |\n"_s.arg(p.theme, p.what, p.fore.name(), p.back.name())
                      .arg(p.ratio(), 0, 'f', 2)
                      .arg(p.needed, 0, 'f', 1)
                      .arg(p.passes() ? u"pass"_s : u"FAIL"_s);
        }
        file.write(md.toUtf8());
    }

private Q_SLOTS:
    void initTestCase() { tk::ui::init(*qApp, lookConfig()); }

    void cleanupTestCase() { writeTable(); }

    // The design system's colours for Radiobird's orange in the Stage mood.
    void theDesignSystemsPairsPass()
    {
        QStringList failures;
        for (const bool dark : {false, true}) {
            const tk::ui::Tokens t = tk::ui::tokensFor(lookConfig().brand, lookConfig().mood, dark);
            for (const Pair& p : tokenPairs(t, dark ? u"dark"_s : u"light"_s)) {
                m_all.append(p);
                if (!p.passes()) {
                    failures << u"%1: %2 %3 on %4 = %5 (needs %6)"_s.arg(p.theme, p.what, p.fore.name(), p.back.name())
                                    .arg(p.ratio(), 0, 'f', 2)
                                    .arg(p.needed);
                }
            }
        }
        QVERIFY2(failures.isEmpty(), qPrintable(failures.join(u'\n')));
    }

    // A style's name in white on its tile (Browse, Home): words of body size, 4.5:1; and a
    // station's initials on its picture: large words, 3:1. Measured beside the words, where the
    // tile is lightest, for every 5th hue.
    void wordsOnTilesAndPicturesStandOut()
    {
        QStringList failures;
        for (const bool dark : {false, true}) {
            tk::ui::setTheme(dark ? tk::ui::Theme::Dark : tk::ui::Theme::Light);
            const QString theme = dark ? u"dark"_s : u"light"_s;
            double worstTile = 21;
            double worstArt = 21;
            int worstTileHue = 0;
            int worstArtHue = 0;
            int tileFails = 0;
            int artFails = 0;
            QColor worstTileBack;
            QColor worstArtBack;
            for (int hue = 0; hue < 360; hue += 5) {
                StyleTile tile(model::Style{.name = u"Talk"_s, .hue = hue});
                tile.resize(tile.sizeHint());
                // Left of the first letter, on the words' line.
                const QColor tileBack = paintedAt(&tile, QPointF(tk::ui::scaled(6), tk::ui::scaled(22)));
                const double tileRatio = contrast(Qt::white, tileBack);
                if (tileRatio < worstTile) {
                    worstTile = tileRatio;
                    worstTileHue = hue;
                    worstTileBack = tileBack;
                }
                tileFails += tileRatio < 4.5 ? 1 : 0;

                model::Station station;
                station.id = u"contrast"_s;
                station.name = u"Contrast FM"_s;
                station.hue = hue;
                StationArt art(tk::ui::scaled(140));
                art.setStation(station);
                art.resize(art.sizeHint());
                // Above and to the left of the initials, in the middle of the picture.
                const QSizeF side = art.size();
                const QColor above = paintedAt(&art, QPointF(side.width() * 0.5, side.height() * 0.22));
                const QColor beside = paintedAt(&art, QPointF(side.width() * 0.12, side.height() * 0.5));
                const QColor artBack = contrast(Qt::white, above) < contrast(Qt::white, beside) ? above : beside;
                const double artRatio = contrast(Qt::white, artBack);
                if (artRatio < worstArt) {
                    worstArt = artRatio;
                    worstArtHue = hue;
                    worstArtBack = artBack;
                }
                artFails += artRatio < 3.0 ? 1 : 0;
            }
            m_all.append({theme, u"white style name on its tile, worst of 72 hues (hue %1; %2 fail)"_s.arg(worstTileHue).arg(tileFails),
                          QColor(Qt::white), worstTileBack, 4.5});
            m_all.append({theme, u"white initials on a station picture, worst of 72 hues (hue %1; %2 fail)"_s.arg(worstArtHue).arg(artFails),
                          QColor(Qt::white), worstArtBack, 3.0});
            if (tileFails > 0) {
                failures << u"%1: white on a style tile reaches only %2:1 (hue %3), %4 of 72 hues under 4.5"_s.arg(theme)
                                .arg(worstTile, 0, 'f', 2)
                                .arg(worstTileHue)
                                .arg(tileFails);
            }
            if (artFails > 0) {
                failures << u"%1: initials on a station picture reach only %2:1 (hue %3), %4 of 72 hues under 3"_s.arg(theme)
                                .arg(worstArt, 0, 'f', 2)
                                .arg(worstArtHue)
                                .arg(artFails);
            }
        }
        tk::ui::setTheme(tk::ui::Theme::Light);
        if (!failures.isEmpty()) {
            qWarning().noquote() << failures.join(u'\n');
        }
        QVERIFY2(failures.isEmpty(), qPrintable(failures.join(u'\n')));
    }

    // A light hue is made darker for the words on it, never another hue: the tiles stay a family.
    void aGroundKeepsItsHue()
    {
        for (int hue = 0; hue < 360; hue += 5) {
            const QColor as = hueColor(hue, 0.56, 0.40);
            const QColor ground = groundColor(hue, 0.56, 0.40, 4.5);
            QVERIFY2(contrast(Qt::white, ground) >= 4.5, qPrintable(QString::number(hue)));
            QVERIFY(ground.lightnessF() <= as.lightnessF());
            QVERIFY2(std::abs(ground.hslHueF() - as.hslHueF()) < 0.01F || ground.lightnessF() < 0.05F,
                     qPrintable(QString::number(hue)));
            if (contrast(Qt::white, as) >= 4.55) {
                QCOMPARE(ground, as);
            }
        }
    }
};

QTEST_MAIN(TstUiContrast)
#include "tst_ui_contrast.moc"
