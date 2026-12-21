#include "saved_profiles.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <wincrypt.h>
#endif

using namespace Qt::StringLiterals;

namespace sunlens {
namespace {

constexpr qint64 MaxProfileSize = 512 * 1024;
#ifndef Q_OS_WIN
constexpr auto PrivatePermissions = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
#endif

QString profilePath(const QString& mode) {
    if (mode != u"proxy" && mode != u"double-proxy" && mode != u"subscriptions")
        return {};
    const auto configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return configDir.isEmpty() ? QString{} : QDir(configDir).filePath(mode + u".profile"_s);
}

#ifdef Q_OS_WIN
QByteArray protectProfile(const QByteArray& data, bool encrypt) {
    DATA_BLOB input{static_cast<DWORD>(data.size()),
                    reinterpret_cast<BYTE*>(const_cast<char*>(data.constData()))};
    DATA_BLOB output{};
    const auto success =
        encrypt ? CryptProtectData(&input, L"SUNLENS saved profile", nullptr, nullptr, nullptr,
                                   CRYPTPROTECT_UI_FORBIDDEN, &output)
                : CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr,
                                     CRYPTPROTECT_UI_FORBIDDEN, &output);
    if (!success)
        return {};
    const QByteArray result(reinterpret_cast<const char*>(output.pbData), output.cbData);
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);
    return result;
}
#endif

} // namespace

QVariantMap SavedProfiles::load(const QString& mode) const {
    QFile file(profilePath(mode));
    if (file.fileName().isEmpty() || !file.open(QIODevice::ReadOnly))
        return {};
    auto data = file.read(MaxProfileSize + 1);
    if (data.size() > MaxProfileSize)
        return {};
#ifdef Q_OS_WIN
    data = protectProfile(data, false);
#endif
    return QJsonDocument::fromJson(data).object().toVariantMap();
}

bool SavedProfiles::save(const QString& mode, const QVariantMap& profile) const {
    const auto path = profilePath(mode);
    if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    auto data = QJsonDocument(QJsonObject::fromVariantMap(profile)).toJson(QJsonDocument::Compact);
    if (data.size() > MaxProfileSize)
        return false;
#ifdef Q_OS_WIN
    data = protectProfile(data, true);
    if (data.isEmpty() || data.size() > MaxProfileSize)
        return false;
#endif
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
#ifndef Q_OS_WIN
    if (!file.setPermissions(PrivatePermissions))
        return false;
#endif
    return file.write(data) == data.size() && file.commit();
}

bool SavedProfiles::forget(const QString& mode) const {
    QFile file(profilePath(mode));
    return !file.fileName().isEmpty() && (!file.exists() || file.remove());
}

} // namespace sunlens
