#include "ui/parts/text_lines.h"

#include "tk/ui/text.h"

#include <QCoreApplication>
#include <QEvent>
#include <QFontInfo>
#include <QFontMetrics>
#include <QPainter>
#include <QStyle>
#include <QStyleOption>
#include <QTranslator>
#include <QtMath>

#include <algorithm>
#include <optional>

using namespace Qt::StringLiterals;

namespace {

/// The words are English in the code; their English plural forms ("1 station", "12 stations")
/// are a translation of their own, built from translations/radiobox_en.ts. Installed as the
/// application starts, in the app and in every test that shows a window, since any count needs it.
void installEnglishPlurals()
{
    auto* plurals = new QTranslator(QCoreApplication::instance());
    if (plurals->load(u":/i18n/radiobox_en.qm"_s)) {
        QCoreApplication::installTranslator(plurals);
    } else {
        delete plurals;
    }
}

} // namespace

Q_COREAPP_STARTUP_FUNCTION(installEnglishPlurals)

namespace radiobox::ui {

namespace {

std::optional<QLocale>& setClock()
{
    static std::optional<QLocale> locale;
    return locale;
}

} // namespace

QLocale clockLocale()
{
    return setClock().value_or(QLocale::system());
}

void setClockLocale(const QLocale& locale)
{
    setClock() = locale;
}

QString timeOfDay(const QTime& time)
{
    return timeOfDay(time, clockLocale());
}

QString timeOfDay(const QTime& time, const QLocale& formatOf)
{
    return QLocale().toString(time, formatOf.timeFormat(QLocale::ShortFormat));
}

bool clockIn12Hours()
{
    return clockIn12Hours(clockLocale());
}

bool clockIn12Hours(const QLocale& formatOf)
{
    // The am/pm letters of Qt's format, outside the quoted words some formats carry.
    const QString format = formatOf.timeFormat(QLocale::ShortFormat);
    bool quoted = false;
    for (const QChar c : format) {
        if (c == u'\'') {
            quoted = !quoted;
        } else if (!quoted && (c == u'a' || c == u'A')) {
            return true;
        }
    }
    return false;
}

qreal pixelSize(const QFont& font)
{
    if (font.pixelSize() > 0) {
        return font.pixelSize();
    }
    // Points to pixels at the logical 96 dots an inch the mocks are drawn at.
    constexpr qreal kPointsToPixels = 96.0 / 72.0;
    return font.pointSizeF() * kPointsToPixels;
}

int lineBox(const QFont& font, qreal ratio)
{
    return qRound(pixelSize(font) * ratio);
}

bool hasRightToLeft(QStringView text)
{
    return std::ranges::any_of(text, [](QChar c) {
        const QChar::Direction way = c.direction();
        return way == QChar::DirR || way == QChar::DirAL;
    });
}

QString cut(const QString& text, const QFont& font, int width)
{
    return isolated(QFontMetrics(font).elidedText(text, Qt::ElideRight, width));
}

QString isolated(const QString& text)
{
    if (text.isEmpty()) {
        return text;
    }
    // FIRST STRONG ISOLATE ... POP DIRECTIONAL ISOLATE: drawn, never seen.
    constexpr char16_t kFirstStrongIsolate = 0x2068;
    constexpr char16_t kPopIsolate = 0x2069;
    return QChar(kFirstStrongIsolate) + text + QChar(kPopIsolate);
}

Line::Line(const QString& text, tk::ui::Role role, tk::ui::Tone tone, qreal ratio, QWidget* parent)
    : ElidedLabel(text, parent)
    , m_ratio(ratio)
{
    tk::ui::setRole(this, role);
    tk::ui::setTone(this, tone);
    setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
}

Line::~Line() = default;

namespace {

/// The mocks' line box, or the ink of `text` when that is taller: a box of 1.15 times a Noto Sans
/// title cut the tails of its g and y (owner, 2026-12-21), which a browser lets overflow.
int uncutBox(const QFont& font, const QString& text, qreal ratio)
{
    const QRectF ink = QFontMetricsF(font).tightBoundingRect(text);
    return std::max(lineBox(font, ratio), qCeil(ink.height()) + 1);
}

} // namespace

QSize Line::sizeHint() const
{
    // Whole pixels up, and one more: a text exactly as wide as its box must not be cut.
    return {qCeil(QFontMetricsF(font()).horizontalAdvance(text())) + 1, uncutBox(font(), text(), m_ratio)};
}

QSize Line::minimumSizeHint() const
{
    return {0, uncutBox(font(), text(), m_ratio)};
}

void Line::changeEvent(QEvent* event)
{
    ElidedLabel::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        updateGeometry();
    }
}

void Line::paintEvent(QPaintEvent* /*event*/)
{
    // As the label draws itself, with the shown words set apart in their own direction, and the
    // line placed as a browser places it unless that would cut its ink: then moved just enough.
    QPainter painter(this);
    QStyleOption option;
    option.initFrom(this);
    style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, this);
    const QRect area = contentsRect();
    const QString shown = shownText(area.width());
    const QString tip = shown != text() ? tk::ui::plainTip(text()) : QString();
    if (toolTip() != tip) {
        setToolTip(tip);
    }
    const QFontMetricsF metrics(font());
    const QRectF ink = metrics.tightBoundingRect(shown);
    qreal baseline = area.top() + ((area.height() - metrics.ascent() - metrics.descent()) / 2) + metrics.ascent();
    baseline = std::min(baseline, area.bottom() + 1 - ink.bottom());
    baseline = std::max(baseline, area.top() - ink.top());
    // Drawn at its baseline, a whole pixel: placed by its top, the line would take its height
    // from the tallest font in it, and the marks that set the words apart in their direction can
    // come from another font, taller than this one (DejaVu Sans pushed the words 4 px down and
    // cut their tails, on CI). Rounded down, as the words stood before, but never so far up
    // that an accent leaves the box.
    const int at = std::max(qFloor(baseline), qCeil(area.top() - ink.top()));
    const qreal wide = metrics.horizontalAdvance(shown);
    const Qt::Alignment across = QStyle::visualAlignment(layoutDirection(), alignment()) & Qt::AlignHorizontal_Mask;
    qreal x = area.left();
    if (across.testFlag(Qt::AlignRight)) {
        x = area.left() + area.width() - wide;
    } else if (across.testFlag(Qt::AlignHCenter)) {
        x = area.left() + ((area.width() - wide) / 2);
    }
    painter.setPen(palette().color(isEnabled() ? QPalette::Normal : QPalette::Disabled, foregroundRole()));
    painter.drawText(QPointF(x, at), isolated(shown));
}

} // namespace radiobox::ui
