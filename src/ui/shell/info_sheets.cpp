#include "ui/shell/info_sheets.h"

#include "AppCatalog.h"
#include "AppLinks.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QUrlQuery>

using namespace Qt::StringLiterals;

namespace radiobox::ui::info {

namespace {

constexpr int kAppIcon = 64;

QString tr(const char* text, const char* disambiguation = nullptr, int n = -1)
{
    return QCoreApplication::translate("radiobox::ui::info", text, disambiguation, n);
}

/// A changelog line as plain words: no bold, no code marks, links as their words.
QString plain(QString line)
{
    static const QRegularExpression link(uR"(\[([^\]]+)\]\([^)]+\))"_s);
    line.replace(link, u"\\1"_s);
    line.remove(u"**"_s);
    line.remove(u'`');
    return line.trimmed();
}

ktechpit::Package package()
{
    if (qEnvironmentVariableIsSet("SNAP")) {
        return ktechpit::Package::Snap;
    }
    if (qEnvironmentVariableIsSet("FLATPAK_ID")) {
        return ktechpit::Package::Flatpak;
    }
    if (qEnvironmentVariableIsSet("APPIMAGE")) {
        return ktechpit::Package::AppImage;
    }
#ifdef Q_OS_WIN
    return ktechpit::Package::Windows;
#else
    return ktechpit::Package::Native;
#endif
}

ktechpit::AppCatalog* catalog()
{
    ktechpit::CatalogConfig config;
    config.hostAppId = u"radiobox"_s;
    config.package = package();
    config.source = u"radiobox"_s;
    ktechpit::AppCatalog::init(config);
    return ktechpit::AppCatalog::instance();
}

QList<tk::ui::OtherApp> otherApps(ktechpit::AppCatalog* apps)
{
    QStringList notInstalled;
    for (const ktechpit::AppInfo& app : apps->apps()) {
        notInstalled << app.id;
    }
    QList<tk::ui::OtherApp> out;
    for (const ktechpit::AppInfo& app : apps->allApps()) {
        out << tk::ui::OtherApp{.icon = u"app-window"_s,
                                .name = app.name,
                                .line = app.summary,
                                .url = ktechpit::AppLinks::pageUrl(app, apps->config().source, u"menu"_s),
                                .picture = QIcon(apps->icon(app, kAppIcon)),
                                .id = app.id,
                                .installed = !notInstalled.contains(app.id)};
    }
    return out;
}

} // namespace

QList<tk::ui::Release> releasesOf(const QString& changelog)
{
    static const QRegularExpression heading(uR"(^##\s*\[([^\]]+)\])"_s);
    QList<tk::ui::Release> releases;
    tk::ui::Release* now = nullptr;
    tk::ui::NewsGroup* group = nullptr;
    for (const QString& raw : changelog.split(u'\n')) {
        const QString line = raw.trimmed();
        if (const QRegularExpressionMatch m = heading.match(line); m.hasMatch()) {
            releases << tk::ui::Release{.version = m.captured(1), .items = {}};
            now = &releases.last();
            group = nullptr;
            continue;
        }
        if (now == nullptr || line.isEmpty()) {
            continue;
        }
        if (line.startsWith(u"### "_s)) {
            now->groups << tk::ui::NewsGroup{.heading = line.mid(4).trimmed(), .items = {}};
            group = &now->groups.last();
        } else if (line.startsWith(u"- "_s) && group != nullptr) {
            group->items << plain(line.mid(2));
        } else if (raw.startsWith(u"  "_s) && group != nullptr && !group->items.isEmpty()) {
            group->items.last() += u' ' + plain(line);
        } else if (group == nullptr) {
            now->intro += (now->intro.isEmpty() ? QString() : u" "_s) + plain(line);
        }
    }
    return releases;
}

tk::ui::WhatsNewSheet* whatsNewSheet(const QString& changelog, QWidget* parent)
{
    const QList<tk::ui::Release> releases = releasesOf(changelog);
    if (releases.isEmpty()) {
        return nullptr;
    }
    auto* sheet = new tk::ui::WhatsNewSheet(releases, parent);
    sheet->setObjectName(u"whatsNewSheet"_s);
    return sheet;
}

tk::ui::AboutSheet* aboutSheet(const QString& version, QWidget* parent)
{
    tk::ui::AboutInfo about;
    about.appName = u"Radiobox"_s;
    about.version = version;
    about.mark = u"radio"_s;
    // The app's own icon, as the desktop shows it, in place of the mark on the accent.
    about.picture = QGuiApplication::windowIcon();
    about.versionDetails = tk::ui::reportDetails(u"Radiobox "_s + version).join(u'\n');
    about.madeBy = tr("Made by Keshav Bhatt (Ktechpit).");
    about.links = {{u"external-link"_s, tr("Product page"), QUrl(u"https://ktechpit.com/USS/public/product.php?slug=radiobox"_s)},
                   {u"heart"_s, tr("Donate"), QUrl(u"https://ktechpit.com/USS/public/donate.php"_s)},
                   {u"code"_s, tr("Source code"), QUrl(u"https://github.com/keshavbhatt/radiobox"_s)}};
    // Two of the other apps, and See all apps for the rest.
    if (ktechpit::AppCatalog* apps = catalog(); apps != nullptr) {
        for (const ktechpit::AppInfo& app : apps->randomApps(2)) {
            about.moreApps << tk::ui::OtherApp{.icon = u"app-window"_s,
                                               .name = app.name,
                                               .line = app.summary,
                                               .url = ktechpit::AppLinks::pageUrl(app, apps->config().source, u"about"_s),
                                               .picture = QIcon(apps->icon(app, kAppIcon)),
                                               .id = app.id,
                                               .installed = false};
        }
        about.allApps = true;
    }
    auto* sheet = new tk::ui::AboutSheet(about, parent);
    sheet->setObjectName(u"aboutSheet"_s);
    QObject::connect(sheet, &tk::ui::AboutSheet::linkActivated, sheet, [](const QUrl& url) {
        if (url.scheme() == u"https") {
            QDesktopServices::openUrl(url);
        }
    });
    return sheet;
}

QUrl reportUrl(const QString& report)
{
    QUrl url(u"https://github.com/keshavbhatt/radiobox/issues/new"_s);
    QUrlQuery query;
    query.addQueryItem(u"body"_s, QString::fromLatin1(QUrl::toPercentEncoding(report)));
    url.setQuery(query);
    return url;
}

tk::ui::ReportSheet* reportSheet(const QString& version, QWidget* parent)
{
    auto* sheet = new tk::ui::ReportSheet(
        {tk::ui::reportDetails(u"Radiobox "_s + version), tr("nothing about your stations, songs or recordings")},
        parent);
    sheet->setObjectName(u"reportSheet"_s);
    QObject::connect(sheet, &tk::ui::ReportSheet::openPageRequested, sheet, [sheet](const QString& report) {
        QDesktopServices::openUrl(reportUrl(report));
        sheet->finish(true);
    });
    return sheet;
}

tk::ui::MoreAppsSheet* moreAppsSheet(QWidget* parent)
{
    ktechpit::AppCatalog* apps = catalog();
    auto* sheet = new tk::ui::MoreAppsSheet(parent);
    sheet->setObjectName(u"moreAppsSheet"_s);
    const auto fill = [sheet, apps] {
        const QList<tk::ui::OtherApp> list = otherApps(apps);
        sheet->setApps(list);
        sheet->setStatus(tr("%Ln app(s).", nullptr, static_cast<int>(list.size())));
    };
    fill();
    QObject::connect(apps, &ktechpit::AppCatalog::changed, sheet, fill);
    QObject::connect(apps, &ktechpit::AppCatalog::iconReady, sheet, fill);
    QObject::connect(sheet, &tk::ui::MoreAppsSheet::refreshRequested, apps, [sheet, apps] {
        sheet->setRefreshing(true);
        sheet->setStatus(tr("Asking ktechpit.com for the list..."));
        apps->refresh();
    });
    QObject::connect(apps, &ktechpit::AppCatalog::refreshFinished, sheet, [sheet, fill](bool ok) {
        sheet->setRefreshing(false);
        fill();
        if (!ok) {
            sheet->setStatus(tr("Could not reach ktechpit.com. The list is as it was."));
        }
    });
    QObject::connect(sheet, &tk::ui::MoreAppsSheet::getRequested, apps, [apps](const QString& id) {
        for (const ktechpit::AppInfo& app : apps->allApps()) {
            if (app.id == id) {
                ktechpit::AppLinks::openGet(app, u"menu"_s);
            }
        }
    });
    QObject::connect(sheet, &tk::ui::MoreAppsSheet::linkActivated, sheet, [](const QUrl& url) {
        if (url.scheme() == u"https") {
            QDesktopServices::openUrl(url);
        }
    });
    return sheet;
}

} // namespace radiobox::ui::info
