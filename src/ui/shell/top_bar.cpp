#include "ui/shell/top_bar.h"

#include "tk/ui/buttons.h"
#include "tk/ui/fields.h"
#include "tk/ui/style.h"

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QToolButton>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui {

namespace {

// In px at the base text size, as the mocks draw the bar.
constexpr int kHeight = 64;
constexpr int kSearchWide = 460;
constexpr int kSearchNarrow = 300;
/// The catalogue rounded down to the thousand, as "64,000".
constexpr int kRoundTo = 1000;

QString placeholderFor(int count, bool narrow)
{
    // No count while the list is set up (0): it would be only part of the truth.
    if (count < kRoundTo) {
        return narrow ? QCoreApplication::translate("radiobox::ui::TopBar", "Search stations")
                      : QCoreApplication::translate("radiobox::ui::TopBar", "Search stations by name, place or style");
    }
    const QString rounded = QLocale().toString((count / kRoundTo) * kRoundTo);
    return narrow ? QCoreApplication::translate("radiobox::ui::TopBar", "Search %1 stations").arg(rounded)
                  : QCoreApplication::translate("radiobox::ui::TopBar", "Search %1 stations by name, place or style")
                        .arg(rounded);
}

} // namespace

TopBar::TopBar(int stationCount, QWidget* parent)
    : QWidget(parent)
    , m_count(stationCount)
    , m_search(searchField(placeholderFor(stationCount, false), QKeySequence(Qt::CTRL | Qt::Key_K), this))
    , m_add(button(tr("Add station"), tk::ui::Kind::Default, Size::Default, u"plus"_s, this))
    , m_back(iconButton(u"arrow-left"_s, tr("Back"), {}, tk::ui::Kind::Flat, Size::Default, this))
    , m_menu(iconButton(u"menu"_s, tr("Main menu"), QKeySequence(Qt::Key_F10), tk::ui::Kind::Flat, Size::Default, this))
{
    setObjectName(u"topBar"_s);
    setFixedHeight(scaled(kHeight));
    m_search->setFixedHeight(size::controlLarge());
    m_search->setFixedWidth(scaled(kSearchWide));
    m_add->setToolTip(tipWithKey(tr("Add a station by its address"), QKeySequence(Qt::CTRL | Qt::Key_N)));
    m_back->setToolTip(tipWithKey(tr("Back"), QKeySequence(Qt::ALT | Qt::Key_Left)));
    m_back->hide();
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(pad::page(), 0, pad::page(), 0);
    row->setSpacing(gap::related());
    row->addWidget(m_back);
    row->addWidget(m_search);
    row->addStretch(1);
    row->addWidget(m_add);
    row->addWidget(m_menu);
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (!m_quiet) {
            Q_EMIT searchChanged(text);
        }
    });
    connect(m_back, &QToolButton::clicked, this, &TopBar::backRequested);
    connect(m_add, &QPushButton::clicked, this, &TopBar::addStationRequested);
    connect(m_menu, &QToolButton::clicked, this, [this] { Q_EMIT menuRequested(m_menu); });
    connect(notifier(), &StyleNotifier::scaleChanged, this, [this] {
        setFixedHeight(scaled(kHeight));
        m_search->setFixedHeight(size::controlLarge());
        m_search->setFixedWidth(scaled(m_narrow ? kSearchNarrow : kSearchWide));
        layout()->setContentsMargins(pad::page(), 0, pad::page(), 0);
        layout()->setSpacing(gap::related());
    });
}

TopBar::~TopBar() = default;

void TopBar::setStationCount(int count)
{
    m_count = count;
    const QString words = placeholderFor(count, m_narrow);
    m_search->setPlaceholderText(words);
    m_search->setAccessibleName(words);
    const QString key = QKeySequence(Qt::CTRL | Qt::Key_K).toString(QKeySequence::NativeText);
    m_search->setAccessibleDescription(words + u" ("_s + key + u')');
}

void TopBar::setNarrow(bool narrow)
{
    m_narrow = narrow;
    m_search->setFixedWidth(scaled(narrow ? kSearchNarrow : kSearchWide));
    setStationCount(m_count);
}

void TopBar::setBackShown(bool shown)
{
    m_back->setVisible(shown);
}

void TopBar::clearSearchQuietly()
{
    m_quiet = true;
    m_search->clear();
    m_quiet = false;
}

} // namespace radiobox::ui
