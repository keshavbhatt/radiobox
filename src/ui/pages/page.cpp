#include "ui/pages/page.h"

#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "ui/parts/text_lines.h"

#include <QFontInfo>
#include <QFontMetrics>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui {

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

void Page::resizeEvent(QResizeEvent* event)
{
    QScrollArea::resizeEvent(event);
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

} // namespace radiobird::ui
