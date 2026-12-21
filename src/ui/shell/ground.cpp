#include "ui/shell/ground.h"

#include "tk/ui/style.h"
#include "tk/ui/tokens.h"
#include "ui/player/now_backdrop.h"

#include <QPainter>

namespace radiobox::ui {

Ground::Ground(QWidget* parent)
    : QWidget(parent)
{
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
        p.drawImage(QPoint(0, 0), backdrop->picture(size(), devicePixelRatioF()));
        return;
    }
    p.fillRect(rect(), tk::ui::tokens().bg);
    tk::ui::paintWash(&p, this);
}

} // namespace radiobox::ui
