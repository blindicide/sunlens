#include "saved_profiles.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <iostream>

using namespace Qt::StringLiterals;

int main(int argc, char* argv[]) {
    const QTemporaryDir config;
    if (!config.isValid())
        return 1;
    // Keep saved-profile tests isolated from the real settings.
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(config.path()));
    qputenv("LOCALAPPDATA", QFile::encodeName(config.path()));
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(u"SUNLENS"_s);
    QCoreApplication::setApplicationName(u"profile-fixture-"_s + QFileInfo(config.path()).fileName());
    QStandardPaths::setTestModeEnabled(true);
    const QDir storage(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
    const QString proxy = u"proxy"_s;
    const QString chain = u"double-proxy"_s;
    const QString path = storage.filePath(u"double-proxy.profile"_s);
    const QVariantMap proxyForm{{u"protocol"_s, u"socks5"_s}, {u"port"_s, u"1080"_s}};
    const QByteArray fixtureLink("https://subscription.test/fixture");
    const QVariantMap chainForm{{u"link"_s, QString::fromLatin1(fixtureLink)},
                                {u"password"_s, u"synthetic-value"_s},
                                {u"localPort"_s, u"1081"_s}};
    const sunlens::SavedProfiles writer;
    const sunlens::SavedProfiles reader;
    const bool saved = reader.load(proxy).isEmpty() && reader.load(chain).isEmpty() &&
                       writer.save(proxy, proxyForm) && writer.save(chain, chainForm) &&
                       reader.load(proxy) == proxyForm && reader.load(chain) == chainForm;

    QFile file(path);
    bool protectedFile = file.open(QIODevice::ReadOnly);
    if (protectedFile) {
#ifdef Q_OS_WIN
        protectedFile = !file.readAll().contains(fixtureLink);
#else
        using P = QFileDevice;
        const auto exposed = P::ReadGroup | P::WriteGroup | P::ExeGroup |
                             P::ReadOther | P::WriteOther | P::ExeOther;
        protectedFile = !(file.permissions() & exposed);
#endif
    }
    file.close();

    auto updatedChain = chainForm;
    updatedChain.insert(u"localPort"_s, u"8000"_s);
    const bool updated = writer.save(chain, updatedChain) && reader.load(chain) == updatedChain;
    const bool removed = writer.forget(chain) && reader.load(chain).isEmpty() &&
                         reader.load(proxy) == proxyForm && writer.forget(proxy) &&
                         reader.load(proxy).isEmpty();
    QDir().rmdir(storage.absolutePath());
    std::cout << "saved and restored=" << saved << " protected=" << protectedFile
              << " updated=" << updated << " forgotten=" << removed << '\n';
    return saved && protectedFile && updated && removed ? 0 : 1;
}
