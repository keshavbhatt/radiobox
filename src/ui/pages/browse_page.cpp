#include "ui/pages/browse_page.h"

#include "tk/ui/buttons.h"
#include "tk/ui/style.h"
#include "ui/model/sources.h"
#include "ui/parts/flow_row.h"
#include "ui/parts/shelf.h"
#include "ui/parts/text_lines.h"

#include <QHBoxLayout>
#include <QLocale>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui {

namespace {

constexpr int kStyleRows = 2;
constexpr int kCountries = 10;
constexpr int kCountriesNarrow = 7;
constexpr int kLanguages = 10;
constexpr int kLanguagesNarrow = 8;
constexpr int kTopVoted = 12;

QString number(int n)
{
    // In the user's own way of writing numbers (the English of their region, see installWords()).
    return QLocale().toString(n);
}

} // namespace

BrowsePage::BrowsePage(model::Catalogue& catalogue, QWidget* parent)
    : Page(tr("Browse"), parent)
    , m_catalogue(catalogue)
    , m_styles(new Shelf(tr("By style"), tr("All styles"), Shelf::Kind::Styles, widget()))
    , m_topVoted(new Shelf(tr("Top voted"), tr("Show all"), Shelf::Kind::Stations, widget()))
{
    setObjectName(u"browsePage"_s);
    m_styles->setRows(kStyleRows);
    body()->addWidget(m_styles);
    body()->addWidget(chipSection(tr("By country"), model::ChoiceKind::Country, &m_countries, &m_allCountries));
    body()->addWidget(chipSection(tr("By language"), model::ChoiceKind::Language, &m_languages, &m_allLanguages));
    body()->addWidget(m_topVoted);
    body()->addStretch(1);

    connect(m_styles, &Shelf::styleClicked, this,
            [this](const QString& name) { Q_EMIT choiceRequested(model::ChoiceKind::Style, name.toLower(), name); });
    connect(m_styles, &Shelf::linkClicked, this, [this] { Q_EMIT allRequested(model::ChoiceKind::Style); });
    connect(m_topVoted, &Shelf::stationClicked, this, &BrowsePage::playRequested);
    connect(m_topVoted, &Shelf::stationMenuRequested, this, &BrowsePage::stationMenuRequested);
    connect(m_topVoted, &Shelf::linkClicked, this, &BrowsePage::topVotedRequested);
    connect(&m_catalogue, &model::Catalogue::changed, this, &BrowsePage::rebuild);
    rebuild();
}

BrowsePage::~BrowsePage() = default;

QWidget* BrowsePage::chipSection(const QString& title, model::ChoiceKind kind, FlowRow** row, QPushButton** link)
{
    auto* section = new QWidget(widget());
    auto* column = new QVBoxLayout(section);
    column->setContentsMargins(Shelf::bleed(), 0, Shelf::bleed(), 0);
    column->setSpacing(gap::related());
    auto* head = new QHBoxLayout;
    head->setContentsMargins(0, 0, 0, 0);
    head->setSpacing(gap::items());
    head->addWidget(new Line(title, Role::Heading, Tone::Text, leading::kHeading, section), 1, Qt::AlignVCenter);
    *link = button({}, tk::ui::Kind::Link, Size::Default, {}, section);
    head->addWidget(*link, 0, Qt::AlignVCenter);
    connect(*link, &QPushButton::clicked, this, [this, kind] { Q_EMIT allRequested(kind); });
    column->addLayout(head);
    *row = new FlowRow(section);
    (*row)->setObjectName(kind == model::ChoiceKind::Country ? u"countryChips"_s : u"languageChips"_s);
    column->addWidget(*row);
    return section;
}

void BrowsePage::fillChips(FlowRow* row, model::ChoiceKind kind, int count, bool withCounts)
{
    row->clear();
    QList<model::Choice> choices = m_catalogue.choices(kind, count);
    // The user's own country first (Settings, else the desktop's region), then the largest.
    if (kind == model::ChoiceKind::Country && !m_catalogue.homeCountryCode().isEmpty()) {
        const QString home = m_catalogue.homeCountryCode();
        const auto same = [&home](const model::Choice& c) { return c.key.compare(home, Qt::CaseInsensitive) == 0; };
        if (const auto at = std::ranges::find_if(choices, same); at != choices.end()) {
            std::rotate(choices.begin(), at, at + 1);
        } else {
            const QList<model::Choice> every = m_catalogue.choices(kind);
            if (const auto found = std::ranges::find_if(every, same); found != every.end()) {
                choices.prepend(*found);
                if (choices.size() > count) {
                    choices.removeLast();
                }
            }
        }
    }
    for (const model::Choice& choice : std::as_const(choices)) {
        const QString words = withCounts ? choice.label + u' ' + number(choice.count) : choice.label;
        QPushButton* chip = button(words, tk::ui::Kind::Default, Size::Default, {}, row);
        connect(chip, &QPushButton::clicked, this,
                [this, kind, key = choice.key, label = choice.label] { Q_EMIT choiceRequested(kind, key, label); });
        row->addPart(chip);
    }
}

void BrowsePage::rebuild()
{
    const bool narrow = isNarrow();
    const int columns = cardColumns();
    // While the list that comes with the app is put in, a count would be only part of the truth
    // ("Germany 204"): none is shown until it is in.
    const bool counts = !m_catalogue.isSettingUp();
    const auto all = [this, counts](model::ChoiceKind kind, const QString& none, const char* some) {
        return counts ? tr(some).arg(number(m_catalogue.choiceCount(kind))) : none;
    };
    m_styles->setColumns(columns);
    m_styles->setStyles(m_catalogue.topStyles(columns * kStyleRows));
    m_styles->link()->setText(all(model::ChoiceKind::Style, tr("All styles"), QT_TR_NOOP("All %1 styles")));
    fillChips(m_countries, model::ChoiceKind::Country, narrow ? kCountriesNarrow : kCountries, counts);
    m_allCountries->setText(all(model::ChoiceKind::Country, tr("All countries"), QT_TR_NOOP("All %1 countries")));
    fillChips(m_languages, model::ChoiceKind::Language, narrow ? kLanguagesNarrow : kLanguages, false);
    m_allLanguages->setText(all(model::ChoiceKind::Language, tr("All languages"), QT_TR_NOOP("All %1 languages")));
    m_topVoted->setColumns(columns);
    m_topVoted->setStations(m_catalogue.topVoted(kTopVoted));
}

void BrowsePage::setNarrow(bool narrow)
{
    const bool changed = narrow != isNarrow();
    Page::setNarrow(narrow);
    if (changed) {
        rebuild();
    }
}

void BrowsePage::fitColumns()
{
    rebuild();
}

void BrowsePage::setPlaying(const QString& stationId)
{
    m_topVoted->setPlaying(stationId);
}

} // namespace radiobox::ui
