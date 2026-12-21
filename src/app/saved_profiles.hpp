#pragma once

#include <QObject>
#include <QVariantMap>

namespace sunlens {

class SavedProfiles final : public QObject {
    Q_OBJECT

  public:
    using QObject::QObject;

    Q_INVOKABLE QVariantMap load(const QString& mode) const;
    Q_INVOKABLE bool save(const QString& mode, const QVariantMap& profile) const;
    Q_INVOKABLE bool forget(const QString& mode) const;
};

} // namespace sunlens
