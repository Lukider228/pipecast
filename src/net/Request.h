#pragma once

#include <QNetworkRequest>
#include <QString>
#include <QUrl>

namespace sp {

/// A request that says who is asking: the name shows who came calling, and we can
/// be told apart from a browser in somebody's logs if they care to.
inline QNetworkRequest politeRequest(const QUrl &url)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Pipecast/" PIPECAST_VERSION " (+https://github.com/Lukider228/pipecast)"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    // Without it a connection that has died silently leaves "searching…" on the
    // screen for good.
    request.setTransferTimeout(20000);
    return request;
}

} // namespace sp
