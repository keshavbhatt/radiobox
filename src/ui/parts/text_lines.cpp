#include "ui/parts/text_lines.h"

#include <QEvent>
#include <QFontInfo>
#include <QFontMetrics>
#include <QtMath>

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

} // namespace radiobird::ui
