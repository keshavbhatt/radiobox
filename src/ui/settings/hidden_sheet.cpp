#include "ui/settings/hidden_sheet.h"

#include "tk/ui/buttons.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "ui/model/options.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui::settings {

HiddenSheet::HiddenSheet(model::Options& options, QWidget* parent)
    : Sheet(tr("Hidden stations"), parent)
    , m_options(options)
    , m_rows(new QVBoxLayout)
{
    setObjectName(u"hiddenSheet"_s);
    m_rows->setSpacing(gap::items());
    auto* intro = label(tr("They are left out of Home, Browse and search. Show one again to see it there."), Role::Body,
                        Tone::Muted, this);
    intro->setWordWrap(true);
    body()->addWidget(intro);
    body()->addLayout(m_rows);
    setCloseFoot();
    connect(&m_options, &model::Options::hiddenStationsChanged, this, &HiddenSheet::refresh);
    refresh();
}

HiddenSheet::~HiddenSheet() = default;

void HiddenSheet::refresh()
{
    while (QLayoutItem* item = m_rows->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }
    const QList<model::HiddenStation> hidden = m_options.hiddenStations();
    if (hidden.isEmpty()) {
        m_rows->addWidget(label(tr("No station is hidden."), Role::Body, Tone::Text, this));
        return;
    }
    for (const model::HiddenStation& station : hidden) {
        auto* row = new QWidget(this);
        row->setObjectName(u"hiddenRow"_s);
        auto* line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(gap::groups());
        auto* words = new QVBoxLayout;
        words->setSpacing(gap::small());
        auto* name = new ElidedLabel(station.name, row);
        words->addWidget(name);
        if (station.hiddenAt.isValid()) {
            words->addWidget(label(tr("Hidden on %1").arg(QLocale().toString(station.hiddenAt.date(), u"d MMMM yyyy"_s)),
                                   Role::Small, Tone::Muted, row));
        }
        line->addLayout(words, 1);
        QPushButton* show = button(tr("Show again"), Kind::Default, Size::Default, {}, row);
        show->setObjectName(u"showAgain"_s);
        show->setAccessibleName(tr("Show %1 again").arg(station.name));
        connect(show, &QPushButton::clicked, this, [this, id = station.id] { m_options.showStation(id); });
        line->addWidget(show, 0, Qt::AlignVCenter);
        m_rows->addWidget(row);
    }
}

} // namespace radiobird::ui::settings
