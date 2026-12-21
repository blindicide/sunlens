#include "double_proxy.hpp"
#include "proxy.hpp"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QNetworkReply>
#include <QStandardPaths>
#include <QTcpServer>
#include <QUrlQuery>
#include <QUuid>

using namespace Qt::StringLiterals;

namespace sunlens {
namespace {

constexpr qsizetype SubscriptionLimit = 2 * 1024 * 1024;
constexpr int StartupTimeout = 10000;
constexpr int DownloadTimeout = 15000;
constexpr int LatencyTimeout = 5000;
constexpr int ConcurrentTests = 4;

QString nodeTag(int index) { return u"node-%1"_s.arg(index); }

QString coreExecutable() {
#ifdef Q_OS_WIN
    const auto name = u"sing-box.exe"_s;
#else
    const auto name = u"sing-box"_s;
#endif
    const auto bundled = QCoreApplication::applicationDirPath() + u"/cores/sing-box/"_s + name;
    return QFileInfo(bundled).isExecutable() ? bundled : QStandardPaths::findExecutable(name);
}

QByteArray makeCoreConfig(const Subscription& subscription, int nodeIndex, const QNetworkProxy& proxy,
                          int localPort, quint16 controlPort, const QByteArray& controlKey) {
    const QJsonObject upstream{{u"type"_s, u"http"_s},
                               {u"tag"_s, u"upstream"_s},
                               {u"server"_s, proxy.hostName()},
                               {u"server_port"_s, proxy.port()},
                               {u"username"_s, proxy.user()},
                               {u"password"_s, proxy.password()}};
    QJsonArray outbounds{upstream};
    for (qsizetype i = 0; i < subscription.nodes.size(); ++i) {
        auto node = subscription.nodes.at(i).outbound;
        node.insert(u"tag"_s, nodeTag(static_cast<int>(i)));
        node.insert(u"detour"_s, u"upstream"_s);
        outbounds.append(node);
    }
    const QJsonObject inbound{{u"type"_s, u"mixed"_s},
                              {u"listen"_s, u"127.0.0.1"_s},
                              {u"listen_port"_s, localPort},
                              {u"set_system_proxy"_s, false}};
    const QJsonObject localDns{{u"type"_s, u"local"_s}, {u"tag"_s, u"system"_s}};
    const QJsonObject route{
        {u"rules"_s, QJsonArray{QJsonObject{{u"network"_s, u"udp"_s}, {u"action"_s, u"reject"_s}}}},
        {u"final"_s, nodeTag(nodeIndex)}};
    const QJsonObject control{{u"external_controller"_s, u"127.0.0.1:%1"_s.arg(controlPort)},
                              {u"secret"_s, QString::fromLatin1(controlKey)},
                              {u"access_control_allow_origin"_s, QJsonArray{u"http://127.0.0.1"_s}}};
    return QJsonDocument(QJsonObject{
                             {u"log"_s, QJsonObject{{u"level"_s, u"info"_s}}},
                             {u"dns"_s, QJsonObject{{u"servers"_s, QJsonArray{localDns}}}},
                             {u"inbounds"_s, localPort ? QJsonArray{inbound} : QJsonArray{}},
                             {u"outbounds"_s, outbounds},
                             {u"route"_s, route},
                             {u"experimental"_s, QJsonObject{{u"clash_api"_s, control}}},
                         })
        .toJson(QJsonDocument::Compact);
}

} // namespace

DoubleProxyController::DoubleProxyController(QObject* parent) : QObject(parent) {
    controlNetwork_.setProxy(QNetworkProxy::NoProxy);
    trafficTimer_.setInterval(1000);
    connect(&trafficTimer_, &QTimer::timeout, this, &DoubleProxyController::sampleTraffic);
    deadline_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        if (state_ == State::Downloading && reply_) {
            downloadTimedOut_ = true;
            reply_->abort();
        } else if (state_ == State::Starting) {
            stopCore(tr("sing-box не успел запуститься."));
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
            clearTests();
            update(State::Idle, state_ == State::Stopping ? stopReason_
                                                           : tr("Не удалось запустить sing-box."));
        }
    });
    connect(&core_, &QProcess::finished, this, [this] {
        deadline_.stop();
        coreConfig_.clear();
        trafficTimer_.stop();
        endingSession_ = false;
        ++generation_;
        if (trafficReply_)
            trafficReply_->abort();
        clearTests();
        auto reason = tr("sing-box завершил работу.");
        if (state_ == State::Stopping)
            reason = stopReason_;
        else if (state_ == State::Starting)
            reason = tr("sing-box не запустился. Проверьте версию ядра и доступность порта.");
        if (localPort_ && trafficAvailable_) {
            const QLocale locale;
            trafficStatus_ = tr("За сеанс: ↓ %1 / ↑ %2")
                                 .arg(locale.formattedDataSize(downTotal_),
                                      locale.formattedDataSize(upTotal_));
            emit trafficChanged();
        }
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

QStringList DoubleProxyController::latency() const { return latency_; }
bool DoubleProxyController::testing() const { return !testQueue_.isEmpty() || activeTests_ > 0; }
QString DoubleProxyController::traffic() const { return trafficStatus_; }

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
        latency_.clear();
        emit latencyChanged();
        emit nodesChanged();
        update(State::Idle, {});
    }
}

bool DoubleProxyController::validSubscriptionLink(const QString& link) {
    const QUrl url(link.trimmed(), QUrl::StrictMode);
    return url.isValid() && url.scheme() == u"https" && !url.host().isEmpty() &&
           url.userInfo().isEmpty();
}

void DoubleProxyController::load(const QString& link, const QString& host, int port,
                                 const QString& username, const QString& password) {
    if (state_ != State::Idle)
        return;
    clearSubscription();
    upstream_ = {};
    const QUrl url(link.trimmed(), QUrl::StrictMode);
    if (!validSubscriptionLink(link)) {
        update(State::Idle, tr("Введите HTTPS-ссылку на подписку."));
        return;
    }
    const auto normalized = normalizedProxyHost(host);
    if (normalized.isEmpty() || port < 1 || port > 65535 ||
        (username.isEmpty() && !password.isEmpty())) {
        update(State::Idle, tr("Проверьте адрес, порт и данные входа HTTP-прокси."));
        return;
    }
    const auto request = subscriptionRequest(url);
    if (request.rawHeader("X-HWID").isEmpty()) {
        update(State::Idle, tr("Не удалось получить постоянный идентификатор устройства (HWID)."));
        return;
    }
    upstream_ = QNetworkProxy(QNetworkProxy::HttpProxy, normalized, static_cast<quint16>(port),
                              username, password);
    auto* network = new QNetworkAccessManager(this);
    network->setProxy(upstream_);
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
    else if (reply->error() == QNetworkReply::InsecureRedirectError)
        status = tr("Сервер подписки перенаправил запрос на другой адрес.");
    else if (reply->error() == QNetworkReply::SslHandshakeFailedError)
        status = tr("Не удалось установить доверенное HTTPS-соединение с сервером подписки.");
    else if (code >= 300)
        status = tr("Сервер подписки вернул HTTP %1.").arg(code);
    else if (reply->error() != QNetworkReply::NoError || code < 200)
        status = tr("Не удалось загрузить подписку через HTTP-прокси.");
    else {
        subscription_ = parseSubscription(std::move(body_));
        latency_.fill(tr("Не проверен"), subscription_.nodes.size());
        emit latencyChanged();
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
    launchCore(nodeIndex, localPort);
}

void DoubleProxyController::launchCore(int nodeIndex, int localPort) {
    const auto executable = coreExecutable();
    if (executable.isEmpty()) {
        clearTests();
        update(State::Idle,
               tr("sing-box не найден. Добавьте его в PATH или в cores/sing-box рядом с SUNLENS."));
        return;
    }
    QTcpServer portPicker;
    if (!portPicker.listen(QHostAddress::LocalHost)) {
        clearTests();
        update(State::Idle, tr("Не удалось выделить локальный порт управления."));
        return;
    }
    // Keep the first reservation open while choosing again if it matches the mixed port.
    QTcpServer alternatePort;
    if (portPicker.serverPort() == localPort && !alternatePort.listen(QHostAddress::LocalHost)) {
        clearTests();
        update(State::Idle, tr("Не удалось выделить локальный порт управления."));
        return;
    }
    controlPort_ = alternatePort.isListening() ? alternatePort.serverPort() : portPicker.serverPort();
    controlKey_ = QUuid::createUuid().toByteArray(QUuid::Id128);
    ++generation_;
    localPort_ = localPort;
    if (localPort_) {
        activeNode_ = subscription_.nodes.at(nodeIndex).label;
        downTotal_ = upTotal_ = previousSample_ = 0;
        trafficAvailable_ = false;
        trafficStatus_ = tr("Ожидание счётчиков трафика…");
        emit trafficChanged();
    }
    coreLine_.clear();
    coreConfig_ = makeCoreConfig(subscription_, nodeIndex, upstream_, localPort_, controlPort_,
                                 controlKey_);
    // QProcess may emit started or errorOccurred synchronously on Windows.
    state_ = State::Starting;
    status_ = localPort_ ? tr("Запускаем локальный прокси…") : tr("Запускаем проверку узлов…");
    deadline_.start(StartupTimeout);
    portPicker.close();
    alternatePort.close();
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
            if (localPort_) {
                trafficClock_.start();
                trafficTimer_.start();
                update(State::Running,
                       tr("Локальный прокси HTTP / SOCKS5: 127.0.0.1:%1\nАктивный узел: %2")
                           .arg(localPort_).arg(activeNode_));
                sampleTraffic();
            } else {
                update(State::Testing, tr("Проверяем задержку узлов…"));
                dispatchTests();
            }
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
    if (state_ == State::Running && !endingSession_) {
        endingSession_ = true;
        trafficTimer_.stop();
        update(State::Stopping, tr("Останавливаем локальный прокси…"));
        sampleTraffic();
    } else if (state_ == State::Starting || state_ == State::Testing) {
        stopCore(tr("Локальный прокси остановлен."));
    }
}

QNetworkRequest DoubleProxyController::coreRequest(const QString& path, int timeout) const {
    QNetworkRequest request(QUrl(u"http://127.0.0.1:%1%2"_s.arg(controlPort_).arg(path)));
    request.setRawHeader("Authorization", "Bearer " + controlKey_);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(timeout);
    return request;
}

void DoubleProxyController::sampleTraffic() {
    if (trafficReply_)
        return;
    const bool finalSample = endingSession_;
    const auto generation = generation_;
    auto* reply = controlNetwork_.get(coreRequest(u"/connections"_s, 2000));
    trafficReply_ = reply;
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received) {
        if (received > 4 * 1024 * 1024)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, finalSample] {
        reply->deleteLater();
        trafficReply_.clear();
        if (generation != generation_)
            return;
        const auto counters = QJsonDocument::fromJson(reply->readAll()).object();
        const auto down = counters.value(u"downloadTotal"_s).toInteger(-1);
        const auto up = counters.value(u"uploadTotal"_s).toInteger(-1);
        if (reply->error() == QNetworkReply::NoError && down >= downTotal_ && up >= upTotal_) {
            const auto time = trafficClock_.elapsed();
            const double seconds = qMax<qint64>(time - previousSample_, 1) / 1000.0;
            const auto downRate = static_cast<qint64>((down - downTotal_) / seconds);
            const auto upRate = static_cast<qint64>((up - upTotal_) / seconds);
            downTotal_ = down;
            upTotal_ = up;
            previousSample_ = time;
            trafficAvailable_ = true;
            const QLocale locale;
            trafficStatus_ = tr("Скорость: ↓ %1/с / ↑ %2/с\nЗа сеанс: ↓ %3 / ↑ %4")
                                 .arg(locale.formattedDataSize(downRate), locale.formattedDataSize(upRate),
                                      locale.formattedDataSize(down), locale.formattedDataSize(up));
        } else {
            trafficStatus_ = tr("Счётчики временно недоступны.");
        }
        emit trafficChanged();
        if (finalSample)
            stopCore(tr("Локальный прокси остановлен."));
        else if (endingSession_)
            sampleTraffic();
    });
}

void DoubleProxyController::testLatency(int nodeIndex) {
    if (nodeIndex >= 0 && nodeIndex < subscription_.nodes.size())
        queueTests({nodeIndex});
}

void DoubleProxyController::testAllLatencies() {
    QList<int> indices;
    for (qsizetype i = 0; i < subscription_.nodes.size(); ++i)
        indices.append(static_cast<int>(i));
    queueTests(indices);
}

void DoubleProxyController::queueTests(const QList<int>& nodes) {
    if (nodes.isEmpty() || testing() || (state_ != State::Idle && state_ != State::Running))
        return;
    for (const int index : nodes) {
        latency_[index] = tr("Проверяем…");
        testQueue_.enqueue(index);
    }
    emit latencyChanged();
    if (state_ == State::Running)
        dispatchTests();
    else
        launchCore(nodes.first(), 0);
}

void DoubleProxyController::dispatchTests() {
    while (activeTests_ < ConcurrentTests && !testQueue_.isEmpty()) {
        const int index = testQueue_.dequeue();
        const auto generation = generation_;
        const QUrlQuery query{{u"url"_s, u"https://www.google.com/generate_204"_s},
                             {u"timeout"_s, QString::number(LatencyTimeout)}};
        const auto path = u"/proxies/%1/delay?%2"_s.arg(nodeTag(index), query.toString(QUrl::FullyEncoded));
        ++activeTests_;
        auto* reply = controlNetwork_.get(coreRequest(path, LatencyTimeout + 1500));
        connect(reply, &QNetworkReply::finished, this, [this, reply, index, generation] {
            reply->deleteLater();
            if (generation != generation_ || (state_ != State::Running && state_ != State::Testing))
                return;
            --activeTests_;
            const auto delay = QJsonDocument::fromJson(reply->readAll()).object().value(u"delay"_s).toInt();
            latency_[index] = reply->error() == QNetworkReply::NoError && delay > 0
                                  ? tr("%1 мс").arg(delay) : tr("Нет ответа");
            emit latencyChanged();
            if (!testing() && state_ == State::Testing)
                stopCore(tr("Проверка узлов завершена."));
            else
                dispatchTests();
        });
    }
}

void DoubleProxyController::clearTests() {
    testQueue_.clear();
    activeTests_ = 0;
    for (auto& result : latency_)
        if (result == tr("Проверяем…"))
            result = tr("Не проверен");
    emit latencyChanged();
}

} // namespace sunlens
