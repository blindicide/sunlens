#include "subscription.hpp"
#include "proxy.hpp"

#include <QCoreApplication>
#include <QJsonArray>
#include <QMap>
#include <QRegularExpression>
#include <QSettings>
#include <QSysInfo>
#include <QUrlQuery>
#include <QUuid>

using namespace Qt::StringLiterals;

namespace sunlens {
namespace {

QByteArray subscriptionHwid() {
    // Send an app-scoped UUID, never the operating system's machine ID itself.
    const auto machineId = QSysInfo::machineUniqueId();
    if (!machineId.isEmpty()) {
        const QUuid sunlensNamespace(u"409a25b9-ed45-4263-b21f-e49c09cfd1df"_s);
        return QUuid::createUuidV5(sunlensNamespace, machineId).toByteArray(QUuid::WithoutBraces);
    }

    QSettings settings;
    const auto key = u"subscription/deviceId"_s;
    auto id = QUuid(settings.value(key).toString());
    if (id.isNull()) {
        id = QUuid::createUuid();
        settings.setValue(key, id.toString(QUuid::WithoutBraces));
        settings.sync();
    }
    return settings.status() == QSettings::NoError ? id.toByteArray(QUuid::WithoutBraces)
                                                   : QByteArray{};
}

SubscriptionNode parseNode(const QString& line) {
    const QUrl url(line, QUrl::StrictMode);
    const auto protocol = url.scheme();
    const bool vless = protocol == u"vless";
    if ((!vless && protocol != u"trojan") || !url.isValid() || !url.password().isEmpty() ||
        (!url.path().isEmpty() && url.path() != u"/"))
        return {};

    const auto host = normalizedProxyHost(url.host());
    const int port = url.port(vless ? -1 : 443);
    const auto credential = url.userName();
    static const QRegularExpression uuid(
        uR"(\A[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}\z)"_s,
        QRegularExpression::CaseInsensitiveOption);
    if (host.isEmpty() || port < 1 || port > 65535 || credential.isEmpty() ||
        (vless && !uuid.match(credential).hasMatch()))
        return {};

    QMap<QString, QString> options;
    for (const auto& [key, value] : QUrlQuery(url).queryItems(QUrl::FullyDecoded)) {
        if (options.contains(key))
            return {};
        options.insert(key, value);
    }

    QJsonObject outbound{{u"type"_s, protocol},
                         {u"server"_s, host},
                         {u"server_port"_s, port},
                         {u"network"_s, u"tcp"_s},
                         {vless ? u"uuid"_s : u"password"_s, credential}};
    if (vless) {
        if (options.contains(u"encryption"_s) && options.take(u"encryption"_s) != u"none")
            return {};
        const auto flow = options.take(u"flow"_s);
        if (!flow.isEmpty()) {
            if (flow != u"xtls-rprx-vision")
                return {};
            outbound.insert(u"flow"_s, flow);
        }
    }

    const auto security = options.take(u"security"_s);
    if (security == u"tls" || security == u"reality" || (!vless && security.isEmpty())) {
        QJsonObject tls{{u"enabled"_s, true}};
        const auto sni = options.take(u"sni"_s);
        if (!sni.isEmpty())
            tls.insert(u"server_name"_s, sni);
        const auto alpn = options.take(u"alpn"_s);
        if (!alpn.isEmpty())
            tls.insert(u"alpn"_s, QJsonArray::fromStringList(alpn.split(u',')));
        const auto fingerprint = options.take(u"fp"_s);
        if (!fingerprint.isEmpty() || security == u"reality") {
            tls.insert(u"utls"_s,
                       QJsonObject{{u"enabled"_s, true},
                                   {u"fingerprint"_s, fingerprint.isEmpty() ? u"chrome"_s
                                                                             : fingerprint}});
        }
        if (security == u"reality") {
            const auto key = options.take(u"pbk"_s);
            if (key.isEmpty())
                return {};
            tls.insert(u"reality"_s, QJsonObject{{u"enabled"_s, true},
                                                {u"public_key"_s, key},
                                                {u"short_id"_s, options.take(u"sid"_s)}});
        }
        outbound.insert(u"tls"_s, tls);
    } else if (!vless || (!security.isEmpty() && security != u"none")) {
        return {};
    }
    if (options.contains(u"allowInsecure"_s) && options.take(u"allowInsecure"_s) != u"0")
        return {};

    const auto transport = options.take(u"type"_s);
    if (transport == u"ws") {
        auto path = options.take(u"path"_s);
        if (!path.isEmpty() && !path.startsWith(u'/'))
            return {};
        QJsonObject ws{{u"type"_s, u"ws"_s}, {u"path"_s, path.isEmpty() ? u"/"_s : path}};
        const auto headerHost = options.take(u"host"_s);
        if (!headerHost.isEmpty())
            ws.insert(u"headers"_s, QJsonObject{{u"Host"_s, headerHost}});
        outbound.insert(u"transport"_s, ws);
    } else if (transport == u"grpc") {
        if (options.contains(u"mode"_s) && options.take(u"mode"_s) != u"gun")
            return {};
        outbound.insert(u"transport"_s, QJsonObject{{u"type"_s, u"grpc"_s},
                                                    {u"service_name"_s, options.take(u"serviceName"_s)}});
    } else if (!transport.isEmpty() && transport != u"tcp" && transport != u"raw") {
        return {};
    } else if (options.contains(u"headerType"_s) && options.take(u"headerType"_s) != u"none") {
        return {};
    }
    // Omit unsupported nodes instead of silently changing their connection settings.
    if (!options.isEmpty())
        return {};
    const auto name = url.fragment().trimmed().left(160);
    return {name.isEmpty() ? u"%1 · %2:%3"_s.arg(protocol, host).arg(port) : name, outbound};
}

} // namespace

QNetworkRequest subscriptionRequest(const QUrl& url) {
    QNetworkRequest request(url);
    // Do not forward the device ID (or a subscription URL) to another origin.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::SameOriginRedirectPolicy);
    request.setMaximumRedirectsAllowed(5);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    const auto userAgent = u"SUNLENS/%1"_s.arg(QCoreApplication::applicationVersion());
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent);
    request.setRawHeader("X-HWID", subscriptionHwid());
    return request;
}

Subscription parseSubscription(QByteArray body) {
    body = body.trimmed();
    if (body.startsWith("\xef\xbb\xbf"))
        body.remove(0, 3);
    if (!body.contains("://")) {
        body.replace("\r", "").replace("\n", "").replace(" ", "").replace("\t", "");
        auto decoded = QByteArray::fromBase64Encoding(body, QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded)
            decoded = QByteArray::fromBase64Encoding(
                body, QByteArray::Base64UrlEncoding | QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded)
            return {};
        body = *decoded;
    }
    if (body.startsWith("\xef\xbb\xbf"))
        body.remove(0, 3);

    Subscription subscription;
    for (const auto& raw : body.split('\n')) {
        const auto line = raw.trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        const auto node = parseNode(QString::fromUtf8(line));
        if (node.outbound.isEmpty())
            ++subscription.skipped;
        else
            subscription.nodes.append(node);
    }
    return subscription;
}

} // namespace sunlens
