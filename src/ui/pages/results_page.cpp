#include "ui/pages/results_page.h"

#include "tk/ui/buttons.h"
#include "tk/ui/icons.h"
#include "tk/ui/lists.h"
#include "tk/ui/progress.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/text.h"
#include "ui/model/sources.h"
#include "ui/parts/choice_box.h"
#include "ui/parts/flow_row.h"
#include "ui/parts/rows.h"
#include "ui/parts/shelf.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QToolButton>
#include <QVBoxLayout>

#include <array>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui {

namespace {

/// Rows read from the list at a time, as they come into sight.
constexpr int kPage = 50;
/// The qualities offered, in kbps.
constexpr std::array kQualities{64, 128, 192, 320};
/// The live line's glyph, in px at the base text size.
constexpr int kLiveGlyph = 14;
constexpr int kLiveGap = 6;
/// Rows the empty list keeps room for while it fills.
constexpr int kEmptyStretch = 1;

QString number(int n)
{
    return QLocale(QLocale::English).toString(n);
}

/// Words in typographic quotes, as the mocks write a search.
QString quoted(const QString& text)
{
    return u"\u201c"_s + text + u"\u201d"_s;
}

} // namespace

ResultsPage::ResultsPage(model::Catalogue& catalogue, model::Library& library, QWidget* parent)
    : Page(tr("Search"), parent)
    , m_catalogue(catalogue)
    , m_library(library)
    , m_country(new ChoiceBox(this))
    , m_language(new ChoiceBox(this))
    , m_style(new ChoiceBox(this))
    , m_quality(new ChoiceBox(this))
    , m_format(new ChoiceBox(this))
    , m_sort(new ChoiceBox(this, true))
    , m_count(label({}, Role::Body, Tone::Muted, this))
    , m_ring(new BusyRing(false, this))
    , m_liveIcon(new Icon(u"circle-check"_s, Tone::Muted, scaled(kLiveGlyph), this))
    , m_liveWords(label({}, Role::Small, Tone::Muted, this))
    , m_live(new QWidget(this))
    , m_list(new LongList([this](int index) { return makeRow(index); }, this))
    , m_nothingHolder(new QWidget(this))
{
    setObjectName(u"resultsPage"_s);
    m_country->setAccessibleName(tr("Country"));
    m_language->setAccessibleName(tr("Language"));
    m_style->setAccessibleName(tr("Style"));
    m_quality->setAccessibleName(tr("Quality"));
    m_format->setAccessibleName(tr("Format"));
    m_sort->setAccessibleName(tr("Sort"));
    m_sort->setChoices({tr("Most popular"), tr("Most votes"), tr("Name")},
                       {QString::number(static_cast<int>(model::Sort::Popular)),
                        QString::number(static_cast<int>(model::Sort::Votes)),
                        QString::number(static_cast<int>(model::Sort::Name))});
    QStringList qualityNames{tr("Any quality")};
    QStringList qualityKeys{QString()};
    for (const int kbps : kQualities) {
        qualityNames << tr("%1 kbps or better").arg(kbps);
        qualityKeys << QString::number(kbps);
    }
    m_quality->setChoices(qualityNames, qualityKeys);

    setHeadLine(buildHeadLine());
    m_filters = buildFilters();
    auto* listHolder = new QWidget(widget());
    auto* listColumn = new QVBoxLayout(listHolder);
    listColumn->setContentsMargins(Shelf::bleed(), 0, Shelf::bleed(), 0);
    listColumn->addWidget(m_list);
    new QVBoxLayout(m_nothingHolder);
    m_nothingHolder->layout()->setContentsMargins(0, 0, 0, 0);
    m_list->setParent(listHolder);
    m_nothingHolder->hide();
    body()->addWidget(m_filters);
    body()->addWidget(listHolder);
    body()->addWidget(m_nothingHolder, kEmptyStretch);
    body()->addStretch(0);

    for (ChoiceBox* box : {m_country, m_language, m_style, m_quality, m_format, m_sort}) {
        connect(box, &ChoiceBox::chosen, this, [this] {
            readFilters();
            run();
        });
    }
    connect(&m_catalogue, &model::Catalogue::changed, this, [this] {
        fillChoices();
        run();
    });
    connect(&m_library, &model::Library::favouritesChanged, m_list, &LongList::refresh);
    connect(&m_catalogue, &model::Catalogue::onlineSearchStarted, this, [this](const QString& text) {
        if (text == m_query.text.trimmed()) {
            setOnline(Online::Checking);
        }
    });
    connect(&m_catalogue, &model::Catalogue::onlineSearchUnavailable, this, [this](const QString& text) {
        if (text == m_query.text.trimmed()) {
            setOnline(Online::Offline);
        }
    });
    connect(&m_catalogue, &model::Catalogue::onlineSearchFinished, this,
            [this](const QString& text, const model::Stations& added) {
                if (text != m_query.text.trimmed()) {
                    return;
                }
                // Only those not shown yet; they go under the rows already there.
                QSet<QString> shown;
                for (int i = 0; i < m_localRows; ++i) {
                    shown.insert(stationAt(i).id);
                }
                int found = 0;
                for (const model::Station& s : added) {
                    if (!shown.contains(s.id)) {
                        m_added << s;
                        ++found;
                    }
                }
                setOnline(found > 0 ? Online::Found : Online::Quiet, found);
                showCount();
                m_list->setCount(rowCount());
                if (rowCount() > 0 && !m_nothingHolder->isHidden()) {
                    m_count->parentWidget()->show();
                    m_nothingHolder->hide();
                    m_list->parentWidget()->show();
                    m_filters->show();
                }
            });
    fillChoices();
    run();
}

ResultsPage::~ResultsPage() = default;

QWidget* ResultsPage::buildHeadLine()
{
    auto* line = new QWidget(this);
    auto* row = new QHBoxLayout(line);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(gap::groups());
    row->addWidget(m_count);
    auto* live = new QHBoxLayout(m_live);
    live->setContentsMargins(0, 0, 0, 0);
    live->setSpacing(scaled(kLiveGap));
    live->addWidget(m_ring);
    live->addWidget(m_liveIcon);
    live->addWidget(m_liveWords);
    m_ring->setLineOf(m_liveWords);
    m_liveIcon->setLineOf(m_liveWords);
    row->addWidget(m_live);
    row->addStretch(1);
    m_live->hide();
    return line;
}

QWidget* ResultsPage::buildFilters()
{
    auto* filters = new QWidget(widget());
    auto* row = new QHBoxLayout(filters);
    row->setContentsMargins(Shelf::bleed(), 0, Shelf::bleed(), 0);
    row->setSpacing(gap::related());
    for (ChoiceBox* box : {m_country, m_language, m_style, m_quality, m_format}) {
        row->addWidget(box);
    }
    row->addStretch(1);
    row->addWidget(label(tr("Sort"), Role::Small, Tone::Muted, filters));
    row->addWidget(m_sort);
    return filters;
}

void ResultsPage::fillChoices()
{
    const auto fill = [this](ChoiceBox* box, model::ChoiceKind kind, const QString& any) {
        QStringList names{any};
        QStringList keys{QString()};
        for (const model::Choice& c : m_catalogue.choices(kind)) {
            names << c.label;
            keys << c.key;
        }
        box->setChoices(names, keys);
    };
    fill(m_country, model::ChoiceKind::Country, tr("Any country"));
    fill(m_language, model::ChoiceKind::Language, tr("Any language"));
    fill(m_style, model::ChoiceKind::Style, tr("Any style"));
    fill(m_format, model::ChoiceKind::Format, tr("Any format"));
}

void ResultsPage::setQuery(const model::SearchQuery& query)
{
    m_query = query;
    m_country->setCurrentKey(query.country);
    m_language->setCurrentKey(query.language);
    m_style->setCurrentKey(query.style);
    m_quality->setCurrentKey(query.minBitrate > 0 ? QString::number(query.minBitrate) : QString());
    m_format->setCurrentKey(query.format);
    m_sort->setCurrentKey(QString::number(static_cast<int>(query.sort)));
    run();
}

void ResultsPage::setText(const QString& text)
{
    if (text == m_query.text) {
        return;
    }
    m_query.text = text;
    run();
}

void ResultsPage::readFilters()
{
    m_query.country = m_country->currentKey();
    m_query.language = m_language->currentKey();
    m_query.style = m_style->currentKey();
    m_query.minBitrate = m_quality->currentKey().toInt();
    m_query.format = m_format->currentKey();
    m_query.sort = static_cast<model::Sort>(m_sort->currentKey().toInt());
}

void ResultsPage::openChoices(model::ChoiceKind kind)
{
    if (ChoiceBox* box = filter(kind)) {
        box->setFocus(Qt::OtherFocusReason);
        box->showPopup();
    }
}

ChoiceBox* ResultsPage::filter(model::ChoiceKind kind) const
{
    switch (kind) {
    case model::ChoiceKind::Country:
        return m_country;
    case model::ChoiceKind::Language:
        return m_language;
    case model::ChoiceKind::Style:
        return m_style;
    case model::ChoiceKind::Format:
        break;
    }
    return m_format;
}

void ResultsPage::run()
{
    m_pages.clear();
    m_added.clear();
    setOnline(Online::Quiet);
    m_localCount = m_catalogue.searchCount(m_query);
    // Rows only for the stations the list really gives: the count may be ahead of it.
    m_localRows = m_localCount;
    if (const auto first = static_cast<int>(page(0).size()); first < kPage) {
        m_localRows = std::min(m_localCount, first);
    }
    head()->setTitle(titleText());
    setAccessibleName(titleText());
    showCount();
    const bool nothing = m_localRows == 0 && !m_query.text.trimmed().isEmpty();
    m_count->parentWidget()->setVisible(!nothing);
    if (nothing) {
        showNothing();
    } else {
        m_nothingHolder->hide();
        m_list->parentWidget()->show();
    }
    // A search that found nothing shows no filters, unless one is set: it may be what hides
    // the station.
    const bool filtered = m_query.country.size() + m_query.language.size() + m_query.style.size() +
                              m_query.format.size() + m_query.minBitrate >
                          0;
    m_filters->setVisible(!nothing || filtered);
    m_list->setCount(rowCount());
    verticalScrollBar()->setValue(0);
    m_catalogue.searchOnline(m_query);
}

QString ResultsPage::titleText() const
{
    const QString text = m_query.text.trimmed();
    if (text.isEmpty()) {
        for (ChoiceBox* box : {m_style, m_country, m_language}) {
            if (!box->currentKey().isEmpty()) {
                return box->currentText();
            }
        }
        return tr("All stations");
    }
    // A search for a style is titled with the style.
    for (int i = 1; i < m_style->count(); ++i) {
        if (m_style->itemText(i).compare(text, Qt::CaseInsensitive) == 0) {
            return m_style->itemText(i);
        }
    }
    return quoted(text);
}

QString ResultsPage::countText() const
{
    const int n = m_localCount + static_cast<int>(m_added.size());
    QStringList parts{n == 1 ? tr("1 station") : tr("%1 stations").arg(number(n))};
    for (ChoiceBox* box : {m_country, m_language, m_style, m_quality, m_format}) {
        if (!box->currentKey().isEmpty() && !(box == m_style && titleText() == box->currentText())) {
            parts << box->currentText();
        }
    }
    return parts.join(u", "_s);
}

void ResultsPage::showCount()
{
    m_count->setText(countText());
}

void ResultsPage::setOnline(Online online, int found)
{
    m_online = online;
    m_ring->setVisible(online == Online::Checking);
    m_liveIcon->setVisible(online == Online::Found || online == Online::Offline);
    switch (online) {
    case Online::Quiet:
        break;
    case Online::Checking:
        m_liveWords->setText(tr("Checking for newer stations"));
        setTone(m_liveWords, Tone::Muted);
        break;
    case Online::Found:
        m_liveIcon->setIcon(u"circle-check"_s);
        m_liveIcon->setTone(Tone::Success);
        setTone(m_liveWords, Tone::Success);
        m_liveWords->setText(found == 1 ? tr("1 new station added") : tr("%1 new stations added").arg(found));
        break;
    case Online::Offline:
        m_liveIcon->setIcon(u"wifi-off"_s);
        m_liveIcon->setTone(Tone::Muted);
        setTone(m_liveWords, Tone::Muted);
        m_liveWords->setText(tr("Offline: showing the saved list"));
        break;
    }
    m_live->setVisible(online != Online::Quiet);
}

int ResultsPage::rowCount() const
{
    return m_localRows + static_cast<int>(m_added.size());
}

const model::Stations& ResultsPage::page(int number) const
{
    const auto at = m_pages.constFind(number);
    if (at != m_pages.cend()) {
        return *at;
    }
    return *m_pages.insert(number, m_catalogue.search(m_query, kPage, number * kPage));
}

model::Station ResultsPage::stationAt(int index) const
{
    if (index < 0) {
        return {};
    }
    if (index < m_localRows) {
        return page(index / kPage).value(index % kPage);
    }
    return m_added.value(index - m_localRows);
}

QWidget* ResultsPage::makeRow(int index)
{
    const model::Station station = stationAt(index);
    if (!station.isValid()) {
        // The list changed under a page not read yet: an empty place until it is read again.
        return new QWidget(m_list);
    }
    auto* row = new StationRow(station, m_list);
    row->setMatch(m_query.text.trimmed());
    row->setFavourite(m_library.isFavourite(station.id));
    row->setPlaying(!m_playing.isEmpty() && station.id == m_playing);
    connect(row, &StationRow::clicked, this, [this, row] { Q_EMIT playRequested(row->station()); });
    connect(row, &StationRow::menuRequested, this,
            [this, row](QWidget* anchor, const QPoint& at) { Q_EMIT stationMenuRequested(row->station(), anchor, at); });
    connect(row, &StationRow::favouriteToggled, this,
            [this, row](bool favourite) { m_library.setFavourite(row->station(), favourite); });
    return row;
}

StationRow* ResultsPage::row(int index) const
{
    return qobject_cast<StationRow*>(m_list->row(index));
}

void ResultsPage::setPlaying(const QString& stationId)
{
    if (stationId == m_playing) {
        return;
    }
    m_playing = stationId;
    m_list->refresh();
}

bool ResultsPage::showsNothingFound() const
{
    return !m_nothingHolder->isHidden();
}

void ResultsPage::showNothing()
{
    const QString text = m_query.text.trimmed();
    if (m_nothing != nullptr) {
        m_nothing->hide();
        m_nothing->deleteLater();
    }
    m_nothing = new EmptyState(u"search"_s, tr("No station matches %1").arg(quoted(text)),
                               tr("Check the spelling, or search for fewer words. If you know the station's stream "
                                  "address, you can add it yourself."),
                               EmptyKind::Neutral, m_nothingHolder);
    const QStringList offers = m_catalogue.suggestions(text);
    if (!offers.isEmpty()) {
        auto* row = new FlowRow(m_nothing);
        row->setCentred(true);
        row->addPart(label(tr("Did you mean:"), Role::Small, Tone::Muted, row));
        for (const QString& offer : offers) {
            QPushButton* b = button(offer, tk::ui::Kind::Default, Size::Small, {}, row);
            connect(b, &QPushButton::clicked, this, [this, offer] { Q_EMIT suggestionChosen(offer); });
            row->addPart(b);
        }
        // Between the words and the button, as the mocks place it.
        if (auto* column = qobject_cast<QVBoxLayout*>(m_nothing->layout())) {
            const int at = column->count() - 2;
            column->insertWidget(at, row);
            column->insertSpacing(at, std::max(0, gap::items() - column->spacing()));
        }
    }
    QPushButton* add = button(tr("Add station by address"), tk::ui::Kind::Default, Size::Default, u"plus"_s);
    connect(add, &QPushButton::clicked, this, &ResultsPage::addStationRequested);
    m_nothing->addAction(add);
    m_nothingHolder->layout()->addWidget(m_nothing);
    m_list->parentWidget()->hide();
    m_nothingHolder->show();
}

} // namespace radiobird::ui
