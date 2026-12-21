#include "double_proxy.hpp"
#include "subscription.hpp"

#include <QCoreApplication>
#include <QEventLoop>
#include <QHostAddress>
#include <QSettings>
#include <QSysInfo>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <iostream>

using namespace Qt::StringLiterals;

namespace {

bool subscriptionIdentifiesDevice() {
    const auto url = QUrl(u"https://subscription.test/test"_s);
    const auto first = sunlens::subscriptionRequest(url);
    const auto second = sunlens::subscriptionRequest(url);
    const auto hwid = first.rawHeader("X-HWID");
    return !QUuid(QString::fromLatin1(hwid)).isNull() && hwid != QSysInfo::machineUniqueId() &&
           hwid == second.rawHeader("X-HWID") &&
           first.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() ==
               QNetworkRequest::SameOriginRedirectPolicy;
}

bool parsesSubscription() {
    const QByteArray body =
        "vless://11111111-2222-4333-8444-555555555555@node.test:443"
        "?encryption=none&security=none&type=tcp#Preferred%20node\r\n"
        "trojan://fake%3Apassword@[2001:db8::1]:443?security=tls&type=ws"
        "&sni=node.test&host=node.test&path=%2Ftunnel#Fallback\n"
        "trojan://fake@node.test:443?allowInsecure=1\n"
        "vless://11111111-2222-4333-8444-555555555555@node.test:443"
        "?security=none&type=xhttp\n"
        "vmess://unsupported\n";
    for (const auto& encoded : {body, body.toBase64(),
                                body.toBase64(QByteArray::Base64UrlEncoding |
                                              QByteArray::OmitTrailingEquals)}) {
        const auto subscription = sunlens::parseSubscription(encoded);
        if (subscription.nodes.size() != 2 || subscription.skipped != 3)
            return false;
        const auto& vless = subscription.nodes.at(0);
        const auto& trojan = subscription.nodes.at(1);
        if (vless.label != u"Preferred node" || vless.outbound.value(u"server"_s) != u"node.test"_s ||
            vless.outbound.contains(u"tls"_s) || trojan.outbound.value(u"server"_s) != u"2001:db8::1"_s ||
            trojan.outbound.value(u"password"_s) != u"fake:password"_s ||
            trojan.outbound.value(u"transport"_s).toObject().value(u"path"_s) != u"/tunnel"_s)
            return false;
    }
    return sunlens::parseSubscription(R"({"outbounds":[]})").nodes.isEmpty();
}

bool fetchRequiresProxy() {
    QTcpServer server;
    const QHostAddress loopback(QHostAddress::LocalHost);
    if (!server.listen(loopback))
        return false;
    bool sawConnect = false;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto* socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->peek(8192).contains("\r\n\r\n"))
                return;
            sawConnect |= socket->readAll().startsWith("CONNECT subscription.test:443 HTTP/");
            socket->write("HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\n\r\n");
            socket->disconnectFromHost();
        });
    });

    QEventLoop loop;
    sunlens::DiagnosticLog diagnostics;
    sunlens::DoubleProxyController proxy(nullptr, sunlens::DoubleProxyController::Mode::DoubleProxy, &diagnostics);
    bool finished = false;
    QObject::connect(&proxy, &sunlens::DoubleProxyController::changed, &loop, [&] {
        if (!proxy.busy()) {
            finished = true;
            loop.quit();
        }
    });
    QTimer::singleShot(4000, &loop, &QEventLoop::quit);
    proxy.load(u"https://subscription.test/test-token"_s, u"127.0.0.1"_s, server.serverPort(),
               {}, {});
    if (!finished)
        loop.exec();
    return finished && sawConnect && proxy.nodes().isEmpty() && !proxy.running() &&
           diagnostics.text().contains(proxy.status()) &&
           !diagnostics.text().contains(u"test-token") && !diagnostics.text().contains(u"Qt Network");
}

bool filtersDiagnosticLevels() {
    using Log = sunlens::DiagnosticLog;
    Log log;
    if (log.level() != Log::Minimal)
        return false;
    const auto source = u"fixture"_s;
    log.record(Log::Normal, source, u"normal event"_s);
    log.record(Log::Debug, source, u"debug event"_s);
    log.record(Log::Minimal, source, u"failure"_s);
    if (!log.text().contains(u"failure") || log.text().contains(u"event"))
        return false;
    log.setLevel(Log::Normal);
    log.record(Log::Normal, source, u"normal event"_s);
    log.record(Log::Debug, source, u"debug event"_s);
    if (!log.text().contains(u"normal event") || log.text().contains(u"debug event"))
        return false;
    log.setLevel(Log::Debug);
    log.record(Log::Debug, source, u"debug event"_s);
    const Log restored;
    if (!log.text().contains(u"debug event") || restored.level() != Log::Debug || !restored.text().isEmpty())
        return false;
    log.clear();
    return log.text().isEmpty();
}

} // namespace

int main(int argc, char* argv[]) {
    const QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(u"SUNLENS-tests"_s);
    const QTemporaryDir settingsDir;
    if (!settingsDir.isValid())
        return 1;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    const bool hwid = subscriptionIdentifiesDevice();
    const bool parsing = parsesSubscription();
    const bool connect = fetchRequiresProxy();
    const bool logging = filtersDiagnosticLevels();
    std::cout << "subscription HWID=" << hwid << " parsing=" << parsing
              << " upstream CONNECT=" << connect << " diagnostics=" << logging << '\n';
    return hwid && parsing && connect && logging ? 0 : 1;
}
