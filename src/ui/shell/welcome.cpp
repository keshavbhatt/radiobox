#include "ui/shell/welcome.h"

#include "tk/ui/buttons.h"
#include "tk/ui/fields.h"
#include "tk/ui/progress.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "ui/model/options.h"
#include "ui/model/sources.h"
#include "ui/parts/flow_row.h"

#include <QComboBox>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui {

namespace {

constexpr int kWidth = 500;

/// A style the listener can pick: filled while picked.
void showPicked(QPushButton* chip)
{
    const bool on = chip->isChecked();
    chip->setProperty("kind", on ? u"primary"_s : QString());
    setRole(chip, on ? Role::Label : Role::Small);
    chip->update();
}

} // namespace

WelcomeSheet::WelcomeSheet(model::Options& options, model::Catalogue& catalogue, model::Library& library,
                           QWidget* parent)
    : Sheet(tr("Welcome to Radiobox"), parent)
    , m_options(options)
    , m_catalogue(catalogue)
    , m_country(nullptr)
{
    setObjectName(u"welcomeSheet"_s);
    setWidthPx(kWidth);
    auto* intro = label(tr("Two questions so Home starts with stations you may like. Both can wait."), Role::Body,
                        Tone::Muted, this);
    intro->setWordWrap(true);
    body()->addWidget(intro);

    Field* where = Field::combo(tr("Where are you?"), {}, this);
    where->setObjectName(u"welcomeCountry"_s);
    where->setHelp(tr("Taken from your desktop's region. Radiobox does not look up your location."));
    m_country = where->comboBox();
    const QString stored = options.value(model::Option::HomeCountry).toString();
    fillCountries((stored.isEmpty() ? options.desktopCountry() : stored).toUpper());
    body()->addWidget(where);
    // The countries come from the stations: in the first start's two seconds only a few are in.
    // The desktop's country is chosen as before, and the list fills itself once the rest is in.
    m_settingUp = busyLine(tr("Setting up the station list. The other countries appear in a moment."), false, this);
    m_settingUp->setVisible(catalogue.isSettingUp());
    body()->addWidget(m_settingUp);
    connect(&catalogue, &model::Catalogue::changed, this, [this] {
        fillCountries(m_country->currentData().toString());
        m_settingUp->setVisible(m_catalogue.isSettingUp());
    });

    auto* listen = new QWidget(this);
    auto* column = new QVBoxLayout(listen);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(gap::small());
    QLabel* question = label(tr("What do you listen to?"), Role::Small, Tone::Muted, listen);
    column->addWidget(question);
    auto* chips = new FlowRow(listen);
    const QStringList picked = options.value(model::Option::Tastes).toStringList();
    for (const QString& name : tasteNames()) {
        QPushButton* chip = button(name, Kind::Default, Size::Small, {}, chips);
        chip->setCheckable(true);
        // As wide as its picked (bolder) self, so that picking it moves nothing.
        chip->setChecked(true);
        showPicked(chip);
        chip->setMinimumWidth(chip->sizeHint().width());
        chip->setChecked(picked.contains(tasteKey(name)));
        showPicked(chip);
        connect(chip, &QPushButton::toggled, chip, [chip] { showPicked(chip); });
        chips->addPart(chip);
        m_tastes << chip;
    }
    question->setBuddy(m_tastes.value(0));
    column->addWidget(chips);
    body()->addWidget(listen);

    const QList<model::ImportSource> found = library.importSources();
    if (!found.isEmpty()) {
        const model::ImportSource& from = found.constFirst();
        m_import = new NoteBox(State::Note, {}, tr("Bring them in"), this);
        m_import->setObjectName(u"welcomeImport"_s);
        m_import->setRichText(
            //: %1 is another radio app, as "Shortwave".
            tr("<b>%Ln station(s) from %1</b> are on this computer.", nullptr, from.stations)
                .arg(from.app.toHtmlEscaped()));
        connect(m_import, &NoteBox::actionTriggered, this, [this, from] {
            keep();
            finish(true);
            Q_EMIT importRequested(from.path, from.app);
        });
        body()->addWidget(m_import);
    }

    const FootButtons foot = setFoot(tr("Start listening"));
    foot.cancel->setText(tr("Not now"));
    setFootLine(State::Note, tr("No account. No ads."));
    connect(foot.primary, &QPushButton::clicked, this, [this] {
        keep();
        finish(true);
    });
    connect(this, &Sheet::closed, this, [this] { m_options.setValue(model::Option::WelcomeDone, true); });
}

WelcomeSheet::~WelcomeSheet() = default;

QStringList WelcomeSheet::tasteNames()
{
    return {tr("Pop"),       tr("Rock"),       tr("Bollywood"), tr("Jazz"),    tr("Classical"), tr("News"),
            tr("Lo-fi"),     tr("Electronic"), tr("Devotional"), tr("Talk"),   tr("Hip hop"),   tr("Oldies")};
}

QString WelcomeSheet::tasteKey(const QString& name)
{
    QString key = name.toLower();
    key.remove(u'-');
    return key;
}

void WelcomeSheet::keep()
{
    const QString code = m_country->currentData().toString();
    m_options.setValue(model::Option::HomeCountry, code == m_options.desktopCountry().toUpper() ? QString() : code);
    QStringList picked;
    for (const QPushButton* chip : std::as_const(m_tastes)) {
        if (chip->isChecked()) {
            picked << tasteKey(chip->text());
        }
    }
    m_options.setValue(model::Option::Tastes, picked);
    m_options.setValue(model::Option::WelcomeDone, true);
}

void WelcomeSheet::fillCountries(const QString& code)
{
    QList<model::Choice> countries = m_catalogue.choices(model::ChoiceKind::Country);
    std::ranges::sort(countries, [](const model::Choice& a, const model::Choice& b) {
        return QString::localeAwareCompare(a.label, b.label) < 0;
    });
    const QSignalBlocker quiet(m_country);
    m_country->clear();
    for (const model::Choice& c : std::as_const(countries)) {
        m_country->addItem(c.label, c.key.toUpper());
    }
    if (m_country->findData(code) < 0 && !code.isEmpty()) {
        m_country->insertItem(0, QLocale::territoryToString(QLocale::codeToTerritory(code)), code);
    }
    m_country->setCurrentIndex(std::max(0, m_country->findData(code)));
}

} // namespace radiobox::ui
