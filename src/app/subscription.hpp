#pragma once

#include <QJsonObject>
#include <QList>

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

} // namespace sunlens
