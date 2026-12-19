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

using namespace Qt::StringLiterals;

namespace {

/// The words are English in the code; their English plural forms ("1 station", "12 stations")
/// are a translation of their own, built from translations/radiobird_en.ts. Installed as the
/// application starts, in the app and in every test that shows a window, since any count needs it.
void installEnglishPlurals()
{
    auto* plurals = new QTranslator(QCoreApplication::instance());
    if (plurals->load(u":/i18n/radiobird_en.qm"_s)) {
        QCoreApplication::installTranslator(plurals);
    } else {
        delete plurals;
    }
}

} // namespace

Q_COREAPP_STARTUP_FUNCTION(installEnglishPlurals)

namespace radiobird::ui {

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

QSize Line::sizeHint() const
{
    // Whole pixels up, and one more: a text exactly as wide as its box must not be cut.
    return {qCeil(QFontMetricsF(font()).horizontalAdvance(text())) + 1, lineBox(font(), m_ratio)};
}

QSize Line::minimumSizeHint() const
{
    return {0, lineBox(font(), m_ratio)};
}

void Line::changeEvent(QEvent* event)
{
    ElidedLabel::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        updateGeometry();
    }
}

void Line::paintEvent(QPaintEvent* event)
{
    if (!hasRightToLeft(text()) && layoutDirection() == Qt::LeftToRight) {
        ElidedLabel::paintEvent(event);
        return;
    }
    // As the label draws itself, with the shown words set apart in their own direction.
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
    style()->drawItemText(&painter, area, static_cast<int>(alignment()), palette(), isEnabled(), isolated(shown),
                          foregroundRole());
}

} // namespace radiobird::ui
