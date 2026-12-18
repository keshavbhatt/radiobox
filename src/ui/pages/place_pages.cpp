#include "ui/pages/place_pages.h"

#include "tk/ui/buttons.h"
#include "tk/ui/surfaces.h"

#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui {

PlacePage::PlacePage(const QString& title, QWidget* parent)
    : Page(title, parent)
{
    body()->addStretch(1);
}

PlacePage::~PlacePage() = default;

NowPlayingPage::NowPlayingPage(QWidget* parent)
    : Page(tr("Now playing"), parent)
{
    setObjectName(u"nowPlayingPage"_s);
    QPushButton* back = button(tr("Back"), tk::ui::Kind::Flat, Size::Default, u"arrow-left"_s, this);
    back->setToolTip(tipWithKey(tr("Back to where you were"), QKeySequence(Qt::Key_Escape)));
    back->setShortcut(QKeySequence(Qt::Key_Escape));
    head()->setBack(back);
    connect(back, &QPushButton::clicked, this, &NowPlayingPage::backRequested);
    body()->addStretch(1);
}

NowPlayingPage::~NowPlayingPage() = default;

} // namespace radiobird::ui
