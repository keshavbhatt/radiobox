#pragma once

#include <QNetworkRequest>
#include <QUrl>

namespace radiobird::services {

/// A request that tells the server nothing about the listener. Qt sends the system's languages
/// and region as Accept-Language unless a request names its own; this names one that is the
/// same for everyone.
///
/// Over HTTP/1.1: Qt 6.11 reads an HTTP/2 connection's socket after the server has closed it
/// for being idle ("QIODevice::read (QSslSocket): device not open", a minute after each song's
/// cover or a page of logos). These requests are one at a time per server and gain nothing
/// from HTTP/2.
[[nodiscard]] inline QNetworkRequest plainRequest(const QUrl& url)
{
    QNetworkRequest request(url);
    request.setRawHeader("Accept-Language", "en");
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    return request;
}

} // namespace radiobird::services
