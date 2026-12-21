#include "double_proxy.hpp"
#include "proxy.hpp"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace sunlens {
namespace {

constexpr qsizetype SubscriptionLimit = 2 * 1024 * 1024;
constexpr int StartupTimeout = 10000;
constexpr int DownloadTimeout = 15000;

QString coreExecutable() {
#ifdef Q_OS_WIN
    const auto name = u"sing-box.exe"_s;
#else
    const auto name = u"sing-box"_s;
#endif
    const auto bundled = QCoreApplication::applicationDirPath() + u"/cores/sing-box/"_s + name;
    return QFileInfo(bundled).isExecutable() ? bundled : QStandardPaths::findExecutable(name);
}

QByteArray makeCoreConfig(QJsonObject node, const QNetworkProxy& proxy, int localPort) {
    const QJsonObject upstream{{u"type"_s, u"http"_s},
                               {u"tag"_s, u"upstream"_s},
                               {u"server"_s, proxy.hostName()},
                               {u"server_port"_s, proxy.port()},
                               {u"username"_s, proxy.user()},
                               {u"password"_s, proxy.password()}};
    node.insert(u"tag"_s, u"subscription"_s);
    node.insert(u"detour"_s, u"upstream"_s);
    const QJsonObject inbound{{u"type"_s, u"mixed"_s},
                              {u"listen"_s, u"127.0.0.1"_s},
                              {u"listen_port"_s, localPort},
                              {u"set_system_proxy"_s, false}};
    const QJsonObject localDns{{u"type"_s, u"local"_s}, {u"tag"_s, u"system"_s}};
    const QJsonObject route{
        {u"rules"_s, QJsonArray{QJsonObject{{u"network"_s, u"udp"_s}, {u"action"_s, u"reject"_s}}}},
        {u"final"_s, u"subscription"_s}};
    return QJsonDocument(QJsonObject{
                             {u"log"_s, QJsonObject{{u"level"_s, u"info"_s}}},
                             {u"dns"_s, QJsonObject{{u"servers"_s, QJsonArray{localDns}}}},
                             {u"inbounds"_s, QJsonArray{inbound}},
                             {u"outbounds"_s, QJsonArray{node, upstream}},
                             {u"route"_s, route},
                         })
        .toJson(QJsonDocument::Compact);
}

} // namespace

DoubleProxyController::DoubleProxyController(QObject* parent) : QObject(parent) {
    deadline_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        if (state_ == State::Downloading && reply_) {
            downloadTimedOut_ = true;
            reply_->abort();
        } else if (state_ == State::Starting) {
            stopCore(tr("sing-box не запустил локальный прокси вовремя."));
        }
    });
    core_.setStandardOutputFile(QProcess::nullDevice());
    connect(&core_, &QProcess::started, this, [this] {
        if (state_ == State::Stopping) {
            core_.kill();
            return;
        }
        const auto written = core_.write(coreConfig_);
        const auto expected = coreConfig_.size();
        coreConfig_.clear();
        core_.closeWriteChannel();
        if (written != expected)
            stopCore(tr("Не удалось передать конфигурацию sing-box."));
    });
    connect(&core_, &QProcess::readyReadStandardError, this, &DoubleProxyController::readCoreStatus);
    connect(&core_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            deadline_.stop();
            coreConfig_.clear();
            update(State::Idle, state_ == State::Stopping ? stopReason_
                                                           : tr("Не удалось запустить sing-box."));
        }
    });
    connect(&core_, &QProcess::finished, this, [this] {
        deadline_.stop();
        coreConfig_.clear();
        auto reason = tr("sing-box завершил работу.");
        if (state_ == State::Stopping)
            reason = stopReason_;
        else if (state_ == State::Starting)
            reason = tr("sing-box не открыл прокси. Проверьте конфигурацию ядра и порт.");
        update(State::Idle, reason);
    });
}

DoubleProxyController::~DoubleProxyController() {
    core_.disconnect(this);
    if (core_.state() != QProcess::NotRunning) {
        core_.kill();
        core_.waitForFinished(2000);
    }
}

bool DoubleProxyController::busy() const { return state_ != State::Idle && !running(); }

bool DoubleProxyController::running() const { return state_ == State::Running; }

QString DoubleProxyController::status() const { return status_; }

QStringList DoubleProxyController::nodes() const {
    QStringList names;
    for (const auto& node : subscription_.nodes)
        names.append(node.label);
    return names;
}

void DoubleProxyController::update(State state, const QString& status) {
    state_ = state;
    status_ = status;
    emit changed();
}

void DoubleProxyController::clearSubscription() {
    if (state_ == State::Idle && !subscription_.nodes.isEmpty()) {
        subscription_ = {};
        upstream_ = {};
        emit nodesChanged();
        update(State::Idle, {});
    }
}

void DoubleProxyController::load(const QString& link, const QString& host, int port,
                                 const QString& username, const QString& password) {
    if (state_ != State::Idle)
        return;
    clearSubscription();
    upstream_ = {};
    const QUrl url(link.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != u"https" || url.host().isEmpty() ||
        !url.userInfo().isEmpty()) {
        update(State::Idle, tr("Введите HTTPS-ссылку на подписку."));
        return;
    }
    const auto normalized = normalizedProxyHost(host);
    if (normalized.isEmpty() || port < 1 || port > 65535 ||
        (username.isEmpty() && !password.isEmpty())) {
        update(State::Idle, tr("Проверьте адрес, порт и данные входа HTTP-прокси."));
        return;
    }
    upstream_ = QNetworkProxy(QNetworkProxy::HttpProxy, normalized, static_cast<quint16>(port),
                              username, password);
    auto* network = new QNetworkAccessManager(this);
    network->setProxy(upstream_);
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setMaximumRedirectsAllowed(5);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setHeader(QNetworkRequest::UserAgentHeader, u"SUNLENS"_s);
    body_.clear();
    tooLarge_ = false;
    downloadTimedOut_ = false;
    auto* reply = network->get(request);
    reply_ = reply;
    reply->setReadBufferSize(64 * 1024);
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] { collectBody(reply); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, network] {
        finishDownload(reply);
        network->deleteLater();
    });
    deadline_.start(DownloadTimeout);
    update(State::Downloading, tr("Загружаем подписку через HTTP-прокси…"));
}

void DoubleProxyController::collectBody(QNetworkReply* reply) {
    if (reply->bytesAvailable() > SubscriptionLimit - body_.size()) {
        tooLarge_ = true;
        if (!reply->isFinished())
            reply->abort();
        return;
    }
    body_ += reply->readAll();
}

void DoubleProxyController::finishDownload(QNetworkReply* reply) {
    deadline_.stop();
    collectBody(reply);
    reply_.clear();
    const auto code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QString status;
    if (tooLarge_)
        status = tr("Подписка превышает 2 МиБ.");
    else if (downloadTimedOut_)
        status = tr("Время загрузки подписки истекло.");
    else if (code == 407 || reply->error() == QNetworkReply::ProxyAuthenticationRequiredError)
        status = tr("HTTP-прокси требует действительные данные входа.");
    else if (reply->error() == QNetworkReply::SslHandshakeFailedError)
        status = tr("Не удалось установить доверенное HTTPS-соединение с сервером подписки.");
    else if (code >= 300)
        status = tr("Сервер подписки вернул HTTP %1.").arg(code);
    else if (reply->error() != QNetworkReply::NoError || code < 200)
        status = tr("Не удалось загрузить подписку через HTTP-прокси.");
    else {
        subscription_ = parseSubscription(std::move(body_));
        if (subscription_.nodes.isEmpty())
            status = tr("В подписке нет поддерживаемых узлов VLESS или Trojan.");
        else
            status = tr("Загружено узлов: %1. Пропущено: %2.")
                         .arg(subscription_.nodes.size())
                         .arg(subscription_.skipped);
    }
    body_.clear();
    if (subscription_.nodes.isEmpty())
        upstream_ = {};
    emit nodesChanged();
    update(State::Idle, status);
}

void DoubleProxyController::start(int nodeIndex, int localPort) {
    if (state_ != State::Idle || nodeIndex < 0 || nodeIndex >= subscription_.nodes.size())
        return;
    if (localPort < 1 || localPort > 65535) {
        update(State::Idle, tr("Введите локальный порт от 1 до 65535."));
        return;
    }
    const auto executable = coreExecutable();
    if (executable.isEmpty()) {
        update(State::Idle,
               tr("sing-box не найден. Добавьте его в PATH или в cores/sing-box рядом с SUNLENS."));
        return;
    }
    localPort_ = localPort;
    coreLine_.clear();
    coreConfig_ = makeCoreConfig(subscription_.nodes.at(nodeIndex).outbound, upstream_, localPort);
    // QProcess may emit started or errorOccurred synchronously on Windows.
    state_ = State::Starting;
    status_ = tr("Запускаем локальный прокси…");
    deadline_.start(StartupTimeout);
    core_.start(executable, {u"run"_s, u"--disable-color"_s, u"-c"_s, u"stdin"_s});
    if (state_ == State::Starting)
        emit changed();
}

void DoubleProxyController::readCoreStatus() {
    const auto data = core_.readAllStandardError();
    if (state_ != State::Starting)
        return;
    coreLine_ += data;
    const auto lines = coreLine_.split('\n');
    coreLine_ = lines.constLast().right(4096);
    for (qsizetype i = 0; i + 1 < lines.size(); ++i) {
        if (lines.at(i).contains(" sing-box started (")) {
            deadline_.stop();
            coreLine_.clear();
            update(State::Running, tr("Локальный прокси HTTP / SOCKS5: 127.0.0.1:%1").arg(localPort_));
            return;
        }
    }
}

void DoubleProxyController::stopCore(const QString& reason) {
    deadline_.stop();
    stopReason_ = reason;
    update(State::Stopping, tr("Останавливаем локальный прокси…"));
    core_.kill();
}

void DoubleProxyController::stop() {
    if (state_ == State::Running || state_ == State::Starting)
        stopCore(tr("Локальный прокси остановлен."));
}

} // namespace sunlens
