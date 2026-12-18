#include "ui/shell/ground.h"

#include "tk/ui/style.h"
#include "tk/ui/tokens.h"

#include <QPainter>

namespace radiobird::ui {

Ground::Ground(QWidget* parent)
    : QWidget(parent)
{
}

Ground::~Ground() = default;

void Ground::paintEvent(QPaintEvent* /*event*/)
{
    QPainter p(this);
    p.fillRect(rect(), tk::ui::tokens().bg);
    tk::ui::paintWash(&p, this);
}

} // namespace radiobird::ui
