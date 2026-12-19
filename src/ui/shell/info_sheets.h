#pragma once

#include "tk/ui/shared.h"

#include <QList>
#include <QString>

namespace radiobird::ui::info {

/// The versions of a Keep a Changelog text, newest first: each heading "## [x.y.z] - date", its
/// opening line, and its groups ("### Added") with one sentence per item, the bold lead and the
/// Markdown marks taken away.
[[nodiscard]] QList<tk::ui::Release> releasesOf(const QString& changelog);

/// What's new, from the changelog; null when it holds no version.
tk::ui::WhatsNewSheet* whatsNewSheet(const QString& changelog, QWidget* parent);
/// About Radiobird: the version with its details to copy, the link to the product page, and the
/// rows to What's new, Report a problem and Keyboard shortcuts.
tk::ui::AboutSheet* aboutSheet(const QString& version, QWidget* parent);
/// Report a problem: what goes with the report, and the page it opens on.
tk::ui::ReportSheet* reportSheet(const QString& version, QWidget* parent);
/// The address a report opens: the project's issue form with the report as its text.
[[nodiscard]] QUrl reportUrl(const QString& report);
/// Every other app from Ktechpit. The list comes with the app; ktechpit.com is asked for a newer
/// one only once this sheet has been opened (and Refresh asks at once).
tk::ui::MoreAppsSheet* moreAppsSheet(QWidget* parent);

} // namespace radiobird::ui::info
