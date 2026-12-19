#include "ui/shell/page_motion.h"

#include "tk/ui/style.h"
#include "tk/ui/tokens.h"

#include <QCoreApplication>
#include <QEasingCurve>
#include <QEvent>
#include <QPainter>
#include <QVariantAnimation>

using namespace Qt::StringLiterals;

namespace radiobox::ui {

namespace {

/// How far a fading page drifts up as it goes, in px at the base text size.
constexpr int kDrift = 12;
/// How much of the sheets' shade falls on the page Now playing rises over.
constexpr qreal kShade = 0.4;

int lengthOf(PageMotion::Kind kind)
{
    switch (kind) {
    case PageMotion::Kind::Fade:
        return PageMotion::kFadeMs;
    case PageMotion::Kind::Rise:
        return PageMotion::kRiseMs;
    case PageMotion::Kind::Sink:
        return PageMotion::kSinkMs;
    }
    return 0;
}

} // namespace

bool PageMotion::wanted(Kind kind)
{
    return tk::ui::duration(lengthOf(kind)) > 0;
}

QPixmap PageMotion::picture(QWidget* pages)
{
    // From the window, not the pages alone: the ground they are drawn on (Now playing's warm
    // light at the top) is the window's.
    QWidget* top = pages->window();
    return top->grab(QRect(pages->mapTo(top, QPoint(0, 0)), pages->size()));
}

void PageMotion::play(QWidget* pages, const QPixmap& before, Kind kind)
{
    if (pages == nullptr || before.isNull() || !wanted(kind)) {
        return;
    }
    // One at a time: a movement still running is what `before` shows, so it can go.
    for (PageMotion* old : pages->findChildren<PageMotion*>(Qt::FindDirectChildrenOnly)) {
        old->hide();
        old->deleteLater();
    }
    QPixmap after;
    if (kind == Kind::Rise) {
        // The page that came moves, so it is pictured too, laid out as it will be.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        after = picture(pages);
    }
    auto* motion = new PageMotion(pages, before, after, kind);
    motion->show();
    motion->raise();
    motion->m_run->start();
}

PageMotion::PageMotion(QWidget* pages, QPixmap before, QPixmap after, Kind kind)
    : QWidget(pages)
    , m_before(std::move(before))
    , m_after(std::move(after))
    , m_kind(kind)
    , m_run(new QVariantAnimation(this))
{
    setObjectName(u"pageMotion"_s);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
    setGeometry(pages->rect());
    m_run->setStartValue(0.0);
    m_run->setEndValue(1.0);
    m_run->setDuration(tk::ui::duration(lengthOf(kind)));
    m_run->setEasingCurve(kind == Kind::Sink ? QEasingCurve::InCubic : QEasingCurve::OutCubic);
    connect(m_run, &QVariantAnimation::valueChanged, this, [this](const QVariant& done) {
        m_done = done.toReal();
        update();
    });
    connect(m_run, &QVariantAnimation::finished, this, [this] {
        hide();
        deleteLater();
    });
}

void PageMotion::paintEvent(QPaintEvent* /*event*/)
{
    // The pages were resized under it: the pictures no longer fit, so it ends now.
    if (m_before.deviceIndependentSize().toSize() != size()) {
        m_run->stop();
        hide();
        deleteLater();
        return;
    }
    QPainter p(this);
    const qreal high = height();
    switch (m_kind) {
    case Kind::Fade:
        p.setOpacity(1 - m_done);
        p.drawPixmap(QPointF(0, -tk::ui::scaled(kDrift) * m_done), m_before);
        break;
    case Kind::Rise:
        p.drawPixmap(QPointF(0, 0), m_before);
        // The page under darkens a little as Now playing comes over it, as under a sheet.
        p.setOpacity(kShade * m_done);
        p.fillRect(rect(), tk::ui::tokens().scrim);
        p.setOpacity(1);
        p.drawPixmap(QPointF(0, high * (1 - m_done)), m_after);
        break;
    case Kind::Sink:
        p.setOpacity(1 - (0.35 * m_done));
        p.drawPixmap(QPointF(0, high * m_done), m_before);
        break;
    }
}

} // namespace radiobox::ui
