#pragma once

#include <QJsonObject>
#include <QList>
#include <QNetworkRequest>

namespace sunlens {

struct SubscriptionNode {
    QString label;
    QJsonObject outbound;
};

struct Subscription {
    QList<SubscriptionNode> nodes;
    int skipped = 0;
};

[[nodiscard]] Subscription parseSubscription(QByteArray body);
[[nodiscard]] QNetworkRequest subscriptionRequest(const QUrl& url);

} // namespace sunlens
