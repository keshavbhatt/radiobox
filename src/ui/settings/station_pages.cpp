#include "tk/ui/buttons.h"
#include "tk/ui/choices.h"
#include "tk/ui/fields.h"
#include "tk/ui/progress.h"
#include "tk/ui/shared.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "ui/model/options.h"
#include "ui/model/sources.h"
#include "ui/settings/hidden_sheet.h"
#include "ui/settings/settings_pages.h"
#include "ui/settings/settings_parts.h"
#include "ui/player/player_text.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QLabel>
#include <QLocale>
#include <QPushButton>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;
using radiobox::ui::model::Option;

namespace radiobox::ui::settings {

namespace {

constexpr int kKeepWidth = 140;

QString tr(const char* text, const char* disambiguation = nullptr, int n = -1)
{
    return QCoreApplication::translate("radiobox::ui::settings", text, disambiguation, n);
}

QString listTitle(const model::StationListInfo& list, const QDateTime& now)
{
    const int count = list.stations;
    if (list.updating) {
        return tr("%Ln station(s), updating now...", nullptr, count);
    }
    if (!list.updatedAt.isValid()) {
        return tr("%Ln station(s)", nullptr, count);
    }
    //: %1 says when the list was updated: "updated today at 08:10".
    return tr("%Ln station(s), %1", nullptr, count).arg(updatedWords(list.updatedAt, now));
}

/// Home shows stations from: every country of the list, by name, the chosen one or the
/// desktop's selected.
void fillCountries(QComboBox* list, const model::Options& options, model::Catalogue* catalogue)
{
    const QSignalBlocker block(list);
    list->clear();
    QList<model::Choice> countries;
    if (catalogue != nullptr) {
        countries = catalogue->choices(model::ChoiceKind::Country);
    }
    std::ranges::sort(countries, [](const model::Choice& a, const model::Choice& b) {
        return QString::localeAwareCompare(a.label, b.label) < 0;
    });
    for (const model::Choice& c : std::as_const(countries)) {
        list->addItem(c.label, c.key.toUpper());
    }
    const QString chosen = options.value(Option::HomeCountry).toString();
    const QString code = chosen.isEmpty() ? options.desktopCountry() : chosen;
    int at = list->findData(code.toUpper());
    if (at < 0 && !code.isEmpty()) {
        list->insertItem(0, QLocale::territoryToString(QLocale::codeToTerritory(code)), code.toUpper());
        at = 0;
    }
    list->setCurrentIndex(std::max(at, 0));
}

void addSends(SettingsPage* page, model::Options& options)
{
    SettingsSection* sends = page->addSection(tr("What Radiobox sends"));
    addOptionSwitch(sends, options, Option::SearchOnline, tr("Search the online list too"),
                    tr("Sends what you type to radio-browser.info, to find stations added since the last update."));
    addOptionSwitch(sends, options, Option::ReportPlays, tr("Count my plays in the station list"),
                    tr("Tells radio-browser.info which station plays, so the popular lists work."));
    addOptionSwitch(sends, options, Option::SongCovers, tr("Get covers for songs"),
                    tr("Sends the artist and title to MusicBrainz, and when it has no cover to the iTunes and "
                       "Deezer searches, then fetches the picture from where it was found."));
    auto* also = label(tr("Also sent: the station list and its updates come from radio-browser.info, and a vote "
                          "you give goes there. Playing, recording or adding a station connects to that station's "
                          "own server. A station's logo is fetched from the address the station list gives for it, "
                          "often the station's own site, and kept on this computer. More apps from Ktechpit asks ktechpit.com for its list and pictures once you "
                          "open it. Each request names Radiobox and adds nothing about you."),
                       Role::Small, Tone::Muted, sends);
    also->setObjectName(u"alsoSent"_s);
    also->setWordWrap(true);
    sends->addRow(also, also->text());
}

void addHistory(SettingsPage* page, Sheet* sheet, model::Options& options)
{
    SettingsSection* history = page->addSection(tr("Song history"));
    auto* keep = new QComboBox;
    keep->setObjectName(u"keepSongs"_s);
    styleComboPopup(keep);
    keep->setFixedWidth(scaled(kKeepWidth));
    for (const int days : kKeepSongsChoices) {
        keep->addItem(tr("%1 days").arg(days), days);
    }
    const int kept = options.value(Option::KeepSongsDays).toInt();
    // An iterator: a plain pointer only in libstdc++, not with MSVC.
    const auto nearest = std::ranges::min_element( // NOLINT(readability-qualified-auto)
        kKeepSongsChoices, [kept](int a, int b) { return std::abs(a - kept) < std::abs(b - kept); });
    keep->setCurrentIndex(keep->findData(*nearest));
    QObject::connect(keep, &QComboBox::currentIndexChanged, &options, [keep, &options](int index) {
        if (index >= 0) {
            options.setValue(Option::KeepSongsDays, keep->itemData(index).toInt());
        }
    });
    addOptionRow(history, tr("Keep songs for"), {}, keep);

    QPushButton* show = button(tr("Show them"));
    show->setObjectName(u"showHidden"_s);
    const OptionRow hidden = addOptionRow(history, tr("Hidden stations"), {}, show);
    const auto count = [&options, hidden, show] {
        const auto n = options.hiddenStations().size();
        hidden.note->setText(n == 0 ? tr("You have not hidden any station.")
                                    : tr("%n station(s) you chose never to show.", nullptr, static_cast<int>(n)));
        hidden.note->show();
        show->setEnabled(n > 0);
    };
    count();
    QObject::connect(&options, &model::Options::hiddenStationsChanged, show, count);
    QObject::connect(show, &QPushButton::clicked, sheet, [sheet, &options] {
        auto* list = new HiddenSheet(options, sheet->parentWidget());
        list->openOver(sheet);
    });
}

} // namespace

QString updatedWords(const QDateTime& at, const QDateTime& now)
{
    const QString time = player::timeText(at.time());
    const qint64 days = at.date().daysTo(now.date());
    if (days <= 0) {
        return tr("updated today at %1").arg(time);
    }
    if (days == 1) {
        return tr("updated yesterday at %1").arg(time);
    }
    return tr("updated on %1 at %2").arg(QLocale().toString(at.date(), u"d MMMM"_s), time);
}

void fillStations(SettingsPage* page, Sheet* sheet, model::Options& options, model::Catalogue* catalogue)
{
    SettingsSection* list = page->addSection(tr("Station list"));
    QPushButton* update = button(tr("Update now"), Kind::Default, Size::Default, u"refresh-cw"_s);
    update->setObjectName(u"updateNow"_s);
    const QString source = tr("From radio-browser.info, a list kept by volunteers.");
    const OptionRow row = addOptionRow(list, listTitle(options.stationList(), QDateTime::currentDateTime()), source,
                                       update);
    row.title->setObjectName(u"stationListTitle"_s);
    row.note->setObjectName(u"stationListNote"_s);
    // While it updates: a bar whose piece travels (the new list's size is not known before it is
    // read) and the stations read so far, counting up.
    auto* progress = new ProgressLine(tr("Getting the new list from radio-browser.info"));
    progress->setObjectName(u"stationListProgress"_s);
    progress->setFraction(-1);
    list->addRow(progress, progress->words());
    const auto showList = [&options, row, update, source, progress] {
        const model::StationListInfo info = options.stationList();
        row.title->setText(listTitle(info, QDateTime::currentDateTime()));
        row.note->setText(info.failed ? tr("Could not reach radio-browser.info. The list is as it was.") : source);
        update->setEnabled(!info.updating);
        progress->setVisible(info.updating);
        progress->setCount(info.readSoFar > 0 ? tr("%Ln station(s) so far", nullptr, info.readSoFar) : QString());
    };
    showList();
    QObject::connect(&options, &model::Options::stationListChanged, update, showList);
    QObject::connect(update, &QPushButton::clicked, &options, [&options] { options.updateStationList(); });
    addOptionSwitch(list, options, Option::DailyUpdate, tr("Update the list every day"));

    Field* home = Field::combo(tr("Home shows stations from"));
    home->setObjectName(u"homeCountry"_s);
    QComboBox* countries = home->comboBox();
    fillCountries(countries, options, catalogue);
    QObject::connect(countries, &QComboBox::currentIndexChanged, &options, [countries, &options](int index) {
        if (index < 0) {
            return;
        }
        const QString code = countries->itemData(index).toString();
        // The desktop's own country is stored as no choice, so it follows the desktop.
        options.setValue(Option::HomeCountry, code == options.desktopCountry().toUpper() ? QString() : code);
    });
    list->addRow(home, home->labelWidget()->text());

    SettingsSection* shown = page->addSection(tr("What is shown"));
    addOptionSwitch(shown, options, Option::HideDead, tr("Hide stations that do not answer"),
                    tr("After several tries on different days. Until then they are marked."));
    addOptionSwitch(shown, options, Option::OnePerStation, tr("Show each station once"),
                    tr("The same station is often listed several times."));

    addSends(page, options);
    addHistory(page, sheet, options);
}

} // namespace radiobox::ui::settings
