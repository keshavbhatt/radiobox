#include "ui/pages/page.h"

#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"

#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui {

Page::Page(const QString& title, QWidget* parent)
    : QScrollArea(parent)
    , m_title(title)
    , m_content(new QWidget)
    , m_body(new QVBoxLayout(m_content))
    , m_head(new PageHead(title, m_content))
{
    setAccessibleName(title);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::NoFocus);
    m_body->addWidget(m_head);
    setWidget(m_content);
    viewport()->setAutoFillBackground(false);
    m_content->setAutoFillBackground(false);
    fitMargins();
    keepRightMargin(this, m_body, [] { return pad::page(); });
    connect(notifier(), &StyleNotifier::scaleChanged, this, &Page::fitMargins);
}

Page::~Page() = default;

void Page::setNarrow(bool narrow)
{
    m_narrow = narrow;
}

void Page::fitMargins()
{
    // Under the top bar the page starts close: the bar already leaves room.
    m_body->setContentsMargins(pad::page(), gap::small(), pad::page(), pad::page());
    m_body->setSpacing(gap::sections());
}

} // namespace radiobird::ui
