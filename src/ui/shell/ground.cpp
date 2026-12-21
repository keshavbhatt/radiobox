#include "ui/shell/ground.h"

#include "tk/ui/style.h"
#include "tk/ui/tokens.h"
#include "ui/parts/art_fade.h"
#include "ui/player/now_backdrop.h"

#include <QEasingCurve>
#include <QPainter>

namespace radiobox::ui {

Ground::Ground(QWidget* parent)
    : QWidget(parent)
{
    m_fade.setStartValue(0.0);
    m_fade.setEndValue(1.0);
    m_fade.setEasingCurve(QEasingCurve::InOutQuad);
    connect(&m_fade, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    connect(&m_fade, &QVariantAnimation::finished, this, [this] { m_before = {}; });
}

Ground::~Ground() = default;

void Ground::setBackdrop(player::NowBackdrop* backdrop)
{
    m_backdrop = backdrop;
    if (backdrop != nullptr) {
        backdrop->setCanvas(this);
        connect(backdrop, &player::NowBackdrop::changed, this, qOverload<>(&QWidget::update));
    }
    update();
}

void Ground::paintEvent(QPaintEvent* /*event*/)
{
    QPainter p(this);
    if (player::NowBackdrop* backdrop = m_backdrop.data(); backdrop != nullptr && backdrop->isShown()) {
        // Made once for the size: a frame of the visualizer over it only copies the part under it.
        // While the window is being resized, the last one is stretched over the new size (soft
        // colours, nothing to see lost) until the size stays put and a new one is made.
        const QImage& picture = backdrop->picture(size(), devicePixelRatioF());
        const bool fits = picture.deviceIndependentSize().toSize() == size();
        // Other colours (the cover found, the next station) fade in over the last, as the picture
        // does; a new one for another size only replaces the stretched one.
        if (picture.cacheKey() != m_last.cacheKey()) {
            const int length = tk::ui::duration(ArtFade::kFadeMs);
            if (fits && length > 0 && m_last.size() == picture.size() && !backdrop->isResizing()) {
                m_before = m_last;
                m_fade.stop();
                m_fade.setDuration(length);
                m_fade.start();
            }
            m_last = picture;
        }
        if (!m_before.isNull() && m_fade.state() == QAbstractAnimation::Running && fits) {
            p.drawImage(QPoint(0, 0), m_before);
            p.setOpacity(m_fade.currentValue().toReal());
        }
        if (fits) {
            p.drawImage(QPoint(0, 0), picture);
        } else {
            p.drawImage(QRectF(rect()), picture);
        }
        return;
    }
    // Shown again later, it comes in with the page, not faded from what it was then.
    m_last = {};
    m_before = {};
    p.fillRect(rect(), tk::ui::tokens().bg);
    tk::ui::paintWash(&p, this);
}

} // namespace radiobox::ui
