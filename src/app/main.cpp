#include "double_proxy.hpp"
#include "diagnostic_log.hpp"
#include "proxy.hpp"
#include "saved_profiles.hpp"
#include "sunlens/version.hpp"
#include "tun_platform.hpp"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>

namespace {

bool checkWindow(const QQuickWindow& window, bool subscriptionMode = false) {
    const auto* panel = window.findChild<QQuickItem*>(QStringLiteral("connectionPanel"));
    if (!panel || panel->width() < window.width() / 2.0) {
        qWarning("The connection panel lost its share of the window.");
        return false;
    }
    const QRectF viewport(QPointF(), QSizeF(window.size()));
    QList<const char*> controls{"connectionPanel", "connectionTabs"};
    controls += subscriptionMode ? QList<const char*>{"doubleProxyView", "subscriptionLink"}
                                 : QList<const char*>{"proxyHost", "proxyPort", "testProxyButton"};
    for (const auto* name : controls) {
        const auto* item = window.findChild<QQuickItem*>(QString::fromLatin1(name));
        if (!item || !item->isVisible() || item->boundingRect().isEmpty() ||
            !viewport.contains(item->mapRectToScene(item->boundingRect()))) {
            qWarning("The control %s is missing or outside the window.", name);
            return false;
        }
    }
    if (window.icon().pixmap(32, 32).isNull() || !window.property("decorationsReady").toBool()) {
        qWarning("The window icon, logo, or tiled background did not load.");
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char* argv[]) {
#ifdef Q_OS_WIN
    if (argc == 3 && QByteArrayView(argv[1]) == "--signal-tun-console")
        return sunlens::signalTunConsole(argv[2]);
#endif
    QGuiApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("SUNLENS"));
    QCoreApplication::setOrganizationName(QStringLiteral("SUNLENS"));
    QCoreApplication::setApplicationVersion(sunlens::Version);
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/qt/qml/Sunlens/assets/sunlens.png")));
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("5КР001-1 — настольный VPN-клиент"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({QStringLiteral("smoke-test"),
                      QStringLiteral("Проверить загрузку интерфейса без изменения сети.")});
    parser.addOption({QStringLiteral("check-core"),
                      QStringLiteral("Проверить запуск комплектного sing-box без изменения сети.")});
    parser.process(app);
    if (parser.isSet(QStringLiteral("check-core")))
        return sunlens::DoubleProxyController::checkBundledCore() ? 0 : 1;
    QQuickStyle::setStyle(QStringLiteral("Fusion"));
    sunlens::DiagnosticLog diagnostics;
    sunlens::ProxyController proxy(nullptr, &diagnostics);
    sunlens::DoubleProxyController doubleProxy(nullptr, sunlens::DoubleProxyController::Mode::DoubleProxy, &diagnostics);
    sunlens::DoubleProxyController tun(nullptr, sunlens::DoubleProxyController::Mode::Tun, &diagnostics);
    sunlens::SavedProfiles savedProfiles;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("appVersion"), sunlens::Version);
    engine.rootContext()->setContextProperty(QStringLiteral("proxyController"), &proxy);
    engine.rootContext()->setContextProperty(QStringLiteral("doubleProxyController"), &doubleProxy);
    engine.rootContext()->setContextProperty(QStringLiteral("tunController"), &tun);
    engine.rootContext()->setContextProperty(QStringLiteral("savedProfiles"), &savedProfiles);
    engine.rootContext()->setContextProperty(QStringLiteral("diagnosticLog"), &diagnostics);
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Sunlens/qml/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;
    if (parser.isSet(QStringLiteral("smoke-test"))) {
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst());
        if (!window)
            return 1;
        QTimer::singleShot(250, window, [window, &tun] {
            if (!checkWindow(*window)) {
                QCoreApplication::exit(1);
                return;
            }
            window->resize(window->minimumSize());
            QTimer::singleShot(250, window, [window, &tun] {
                auto* tabs = window->findChild<QQuickItem*>(QStringLiteral("connectionTabs"));
                if (!tabs || window->size() != window->minimumSize() || !checkWindow(*window)) {
                    QCoreApplication::exit(1);
                    return;
                }
                tabs->setProperty("currentIndex", 1);
                QTimer::singleShot(100, window, [window, tabs, &tun] {
                    const auto* port = window->findChild<QQuickItem*>(QStringLiteral("localProxyPort"));
                    if (!checkWindow(*window, true) || !port || !port->isVisible()) {
                        QCoreApplication::exit(1);
                        return;
                    }
                    if (!tun.tunAvailable()) {
                        QCoreApplication::exit(0);
                        return;
                    }
                    tabs->setProperty("currentIndex", 2);
                    QTimer::singleShot(100, window, [window, port, tabs] {
                        const auto* connect = window->findChild<QQuickItem*>(QStringLiteral("nodeConnectButton"));
                        if (!checkWindow(*window, true) || port->isVisible() || !connect || !connect->isVisible()) {
                            QCoreApplication::exit(1);
                            return;
                        }
                        tabs->setProperty("currentIndex", 3);
                        QTimer::singleShot(100, window, [window] {
                            const auto* level = window->findChild<QQuickItem*>(QStringLiteral("diagnosticLevel"));
                            QCoreApplication::exit(level && level->isVisible() &&
                                                   level->property("count").toInt() == 3 ? 0 : 1);
                        });
                    });
                });
            });
        });
    }
    return app.exec();
}
