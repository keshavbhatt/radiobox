#include "ui/pages/page.h"

#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "ui/parts/text_lines.h"

#include <QFontInfo>
#include <QCoreApplication>
#include <QEvent>
#include <QFontMetrics>
#include <QScrollBar>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui {

Page::Page(const QString& title, QWidget* parent)
    : QScrollArea(parent)
    , m_title(title)
    , m_content(new QWidget)
    , m_outer(new QVBoxLayout(m_content))
    , m_body(new QVBoxLayout)
    , m_head(new PageHead(title, m_content))
{
    setAccessibleName(title);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::NoFocus);
    m_outer->addWidget(m_head);
    m_outer->addLayout(m_body, 1);
    setWidget(m_content);
    viewport()->setAutoFillBackground(false);
    m_content->setAutoFillBackground(false);
    fitMargins();
    keepRightMargin(this, m_outer, [] { return pad::page() - pad::row(); });
    connect(notifier(), &StyleNotifier::scaleChanged, this, &Page::fitMargins);
    m_content->installEventFilter(this);
}

bool Page::eventFilter(QObject* watched, QEvent* event)
{
    // What it holds needs other room now: so does the place, and the window round it, whose
    // layouts would otherwise keep the width they measured before.
    if (watched == m_content && event->type() == QEvent::LayoutRequest) {
        tellLeast();
    }
    return QScrollArea::eventFilter(watched, event);
}

void Page::tellLeast()
{
    // In the narrow form only: the wide one is shown in windows wide enough for it, and counting
    // it would keep the window from ever growing narrow. And only while shown: a page out of sight
    // has not folded its parts for the window, and would hold it wider. Set as the page's own
    // least width, which every layout up to the window takes at once.
    if (m_telling) {
        return;
    }
    // Measured once the parts that just folded or came back have been laid out.
    m_telling = true;
    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
    m_telling = false;
    const int least = m_narrow && isVisible() ? m_content->minimumSizeHint().width() + verticalScrollBar()->sizeHint().width() : 0;
    if (least != m_least) {
        m_least = least;
        setMinimumWidth(least);
        // The holders up to the window keep the sizes they measured until told (Qt caches them).
        for (QWidget* up = parentWidget(); up != nullptr && !up->isWindow(); up = up->parentWidget()) {
            up->updateGeometry();
        }
    }
}

Page::~Page() = default;

void Page::setHeadLine(QWidget* line)
{
    // The title's column is the one layout in the head's row.
    QLayout* row = m_head->layout();
    for (int i = 0; i < row->count(); ++i) {
        if (auto* words = qobject_cast<QVBoxLayout*>(row->itemAt(i)->layout())) {
            line->setParent(m_head);
            words->addWidget(line);
            m_lined = true;
            fitMargins();
            return;
        }
    }
}

void Page::setSubtitle(const QString& subtitle)
{
    m_head->setSubtitle(subtitle);
    m_lined = !subtitle.isEmpty();
    fitMargins();
}

void Page::setNarrow(bool narrow)
{
    m_narrow = narrow;
    m_columns = cardColumns();
    // Once the page has taken its narrow or wide form, which its own setNarrow() finishes.
    QMetaObject::invokeMethod(this, &Page::tellLeast, Qt::QueuedConnection);
}

int Page::cardColumns() const
{
    // At the base text size; a row never holds more than a shelf's twelve stations.
    constexpr int kColumns = 6;
    constexpr int kColumnsNarrow = 5;
    constexpr int kCardMost = 200;
    constexpr int kColumnsMost = 12;
    const int least = m_narrow ? kColumnsNarrow : kColumns;
    const int room = viewport()->width() - (2 * (pad::page() - pad::row()));
    return std::clamp(room / scaled(kCardMost), least, std::max(least, kColumnsMost));
}

void Page::showEvent(QShowEvent* event)
{
    QScrollArea::showEvent(event);
    QMetaObject::invokeMethod(this, &Page::tellLeast, Qt::QueuedConnection);
}

void Page::hideEvent(QHideEvent* event)
{
    QScrollArea::hideEvent(event);
    QMetaObject::invokeMethod(this, &Page::tellLeast, Qt::QueuedConnection);
}

void Page::resizeEvent(QResizeEvent* event)
{
    QScrollArea::resizeEvent(event);
    // A page that folds its parts for the width it has (Now playing) holds another least width.
    QMetaObject::invokeMethod(this, &Page::tellLeast, Qt::QueuedConnection);
    if (const int columns = cardColumns(); columns != m_columns) {
        m_columns = columns;
        fitColumns();
    }
}

void Page::fitMargins()
{
    // Under the top bar the page starts close: the bar already leaves room. Cards reach a card's
    // padding past the page's margin, so their pictures line up with the words above them; the
    // title and everything else keep the margin.
    const int side = pad::page() - pad::row();
    m_outer->setContentsMargins(side, gap::small(), side, pad::page());
    m_head->layout()->setContentsMargins(pad::row(), 0, pad::row(), 0);
    m_body->setContentsMargins(0, 0, 0, 0);
    m_body->setSpacing(gap::sections());
    // The title's box holds the tails of its letters too; the gap under it is measured from its
    // line, as in the mocks.
    const QFont title = tk::ui::font(Role::Title);
    const int line = qRound(leading::kTitle * QFontInfo(title).pixelSize());
    const int tails = std::max(0, (QFontMetrics(title).height() - line + 1) / 2);
    m_outer->setSpacing(m_lined ? gap::sections() : std::max(0, gap::sections() - tails));
}

} // namespace radiobox::ui
