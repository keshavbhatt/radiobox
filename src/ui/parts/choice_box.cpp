#include "ui/parts/choice_box.h"

#include "tk/ui/fields.h"
#include "tk/ui/overlays.h"
#include "tk/ui/style.h"

#include <QAction>
#include <QActionGroup>
#include <QListView>
#include <QStandardItemModel>
#include <QMenu>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui {

namespace {

// In px at the base text size, as the mocks draw a filter: room for the arrow and the sides
// beside the words, and the narrowest box.
constexpr int kBesideWords = 72;
constexpr int kLeastWidth = 104;

} // namespace

ChoiceBox::ChoiceBox(QWidget* parent, bool asMenu)
    : QComboBox(parent)
    , m_asMenu(asMenu)
{
    setSizeAdjustPolicy(QComboBox::AdjustToContentsOnFirstShow);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setMaxVisibleItems(16);
    styleComboPopup(this);
    // A list of thousands of styles: every line as tall as the first, so opening it measures one.
    if (auto* list = qobject_cast<QListView*>(view())) {
        list->setUniformItemSizes(true);
        list->setLayoutMode(QListView::Batched);
    }
    connect(this, &QComboBox::activated, this, [this] { Q_EMIT chosen(); });
    connect(this, &QComboBox::currentIndexChanged, this, [this] {
        setToolTip(currentText());
        updateGeometry();
    });
    connect(notifier(), &StyleNotifier::scaleChanged, this, [this] { updateGeometry(); });
}

ChoiceBox::~ChoiceBox() = default;

void ChoiceBox::setChoices(const QStringList& names, const QStringList& keys)
{
    const QString key = currentKey();
    const QSignalBlocker block(this);
    // All in one insertion, not one by one: thousands of styles.
    auto* choices = new QStandardItemModel(this);
    QList<QStandardItem*> items;
    items.reserve(names.size());
    for (qsizetype i = 0; i < names.size(); ++i) {
        auto* item = new QStandardItem(names.at(i));
        item->setData(keys.value(i), Qt::UserRole);
        item->setEditable(false);
        items << item;
    }
    choices->invisibleRootItem()->appendRows(items);
    setModel(choices);
    setCurrentKey(key);
    updateGeometry();
}

QString ChoiceBox::currentKey() const
{
    return currentData().toString();
}

void ChoiceBox::setCurrentKey(const QString& key)
{
    const QSignalBlocker block(this);
    setCurrentIndex(std::max(0, findData(key)));
    setToolTip(currentText());
    updateGeometry();
}

QSize ChoiceBox::sizeHint() const
{
    const int words = fontMetrics().horizontalAdvance(currentText());
    return {std::max(scaled(kLeastWidth), words + scaled(kBesideWords)), size::control()};
}

QSize ChoiceBox::minimumSizeHint() const
{
    return sizeHint();
}

void ChoiceBox::showPopup()
{
    if (!m_asMenu) {
        QComboBox::showPopup();
        return;
    }
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setMinimumWidth(width());
    auto* group = new QActionGroup(menu);
    for (int i = 0; i < count(); ++i) {
        QAction* item = menu->addAction(itemText(i));
        item->setCheckable(true);
        item->setChecked(i == currentIndex());
        item->setActionGroup(group);
        connect(item, &QAction::triggered, this, [this, i] {
            if (i != currentIndex()) {
                setCurrentIndex(i);
                Q_EMIT activated(i);
            }
        });
    }
    m_menu = menu;
    connect(menu, &QMenu::aboutToHide, this, [this] { m_menu = nullptr; });
    popUnder(menu, this);
}

} // namespace radiobird::ui
