#include "ui/parts/picture_button.h"

#include "tk/ui/icons.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "ui/parts/station_art.h"

#include <QEvent>
#include <QPainter>

namespace radiobird::ui {

PictureButton::PictureButton(const QString& glyph, const QString& tooltip, int side, QWidget* parent)
    : QAbstractButton(parent)
    , m_glyph(glyph)
    , m_side(side)
{
    setToolTip(tk::ui::plainTip(tooltip));
    setAccessibleName(tooltip);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
    setCursor(Qt::ArrowCursor);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

PictureButton::~PictureButton() = default;

QSize PictureButton::sizeHint() const
{
    const int side = tk::ui::scaled(m_side);
    return {side, side};
}

bool PictureButton::event(QEvent* event)
{
    if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave) {
        update();
    }
    return QAbstractButton::event(event);
}

void PictureButton::paintEvent(QPaintEvent* /*event*/)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    QColor disc = onPicture::button();
    if (isDown() || underMouse()) {
        disc.setAlphaF(std::min(1.0F, disc.alphaF() + 0.2F));
    }
    p.setBrush(disc);
    p.drawEllipse(QRectF(rect()));
    const int glyph = tk::ui::size::icon();
    p.drawPixmap(QPointF((width() - glyph) / 2.0, (height() - glyph) / 2.0),
                 tk::ui::icons::pixmap(m_glyph, tk::ui::color(tk::ui::Tone::White), glyph, devicePixelRatioF()));
}

} // namespace radiobird::ui
