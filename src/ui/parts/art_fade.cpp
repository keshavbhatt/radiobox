#include "ui/parts/art_fade.h"

#include "tk/ui/style.h"

#include <QEasingCurve>
#include <QPainter>
#include <QWidget>

namespace radiobox::ui {

ArtFade::ArtFade(QWidget* host)
    : QObject(host)
    , m_host(host)
{
    m_fade.setStartValue(0.0);
    m_fade.setEndValue(1.0);
    m_fade.setEasingCurve(QEasingCurve::InOutQuad);
    connect(&m_fade, &QVariantAnimation::valueChanged, host, qOverload<>(&QWidget::update));
    connect(&m_fade, &QVariantAnimation::finished, this, [this] {
        m_before = {};
        m_host->update();
    });
}

ArtFade::~ArtFade() = default;

void ArtFade::from()
{
    const int length = tk::ui::duration(kFadeMs);
    if (length <= 0 || !m_host->isVisible() || m_host->size().isEmpty()) {
        m_fade.stop();
        m_before = {};
        return;
    }
    // Only what the part paints, on nothing: the ground round a rounded picture stays the page's.
    // A fade still running is painted as it is now, so the next starts from what is seen.
    const qreal ratio = m_host->devicePixelRatioF();
    QPixmap before(m_host->size() * ratio);
    before.setDevicePixelRatio(ratio);
    before.fill(Qt::transparent);
    m_host->render(&before, QPoint(), QRegion(), QWidget::RenderFlags());
    m_before = before;
    m_fade.stop();
    m_fade.setDuration(length);
    m_fade.start();
}

qreal ArtFade::paintBefore(QPainter* painter) const
{
    if (m_before.isNull() || m_fade.state() != QAbstractAnimation::Running) {
        return 1.0;
    }
    painter->drawPixmap(QPoint(0, 0), m_before);
    return m_fade.currentValue().toReal();
}

bool ArtFade::isRunning() const
{
    return m_fade.state() == QAbstractAnimation::Running;
}

} // namespace radiobox::ui
