#pragma once

#include <QNetworkRequest>
#include <QUrl>

namespace radiobird::services {

/// A request that tells the server nothing about the listener. Qt sends the system's languages
/// and region as Accept-Language unless a request names its own; this names one that is the
/// same for everyone.
[[nodiscard]] inline QNetworkRequest plainRequest(const QUrl& url)
{
    QNetworkRequest request(url);
    request.setRawHeader("Accept-Language", "en");
    return request;
}

} // namespace radiobird::services
