#include "double_proxy.hpp"
#include "proxy.hpp"
#include "tun_platform.hpp"

#include <QCoreApplication>
#include <QDir>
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
constexpr int ShutdownTimeout = 5000;

QString nodeTag(int index) { return u"node-%1"_s.arg(index); }

QString tunLockPath() {
#ifdef Q_OS_WIN
    // The Windows installer puts the app in a fixed, protected directory.
    return QCoreApplication::applicationDirPath() + u"/sunlens-tun.lock"_s;
#else
    return u"/run/sunlens-tun.lock"_s;
#endif
}

QString bundledCore() {
#ifdef Q_OS_WIN
    const auto name = u"sing-box.exe"_s;
#else
    const auto name = u"sing-box"_s;
#endif
    const QDir appDir(QCoreApplication::applicationDirPath());
#ifdef Q_OS_LINUX
    const auto installed = QDir::cleanPath(appDir.filePath(u"../lib/sunlens/cores/sing-box/"_s + name));
    if (QFileInfo(installed).isExecutable())
        return installed;
#endif
    const auto portable = appDir.filePath(u"cores/sing-box/"_s + name);
    return QFileInfo(portable).isExecutable() ? portable : QString{};
}

QString coreExecutable(bool tunSession) {
    const auto bundled = bundledCore();
    if (!bundled.isEmpty())
        return bundled;
#ifdef Q_OS_WIN
    return tunSession ? QString{} : QStandardPaths::findExecutable(u"sing-box.exe"_s);
#else
    if (tunSession)
        return QStandardPaths::findExecutable(u"sing-box"_s, {u"/usr/local/bin"_s, u"/usr/bin"_s});
    return QStandardPaths::findExecutable(u"sing-box"_s);
#endif
}

void configureCoreProcess(QProcess& process, const QString& executable) {
    process.setProgram(executable);
#ifdef Q_OS_LINUX
    auto environment = QProcessEnvironment::systemEnvironment();
    if (executable == bundledCore())
        environment.insert(u"LD_LIBRARY_PATH"_s, QFileInfo(executable).absolutePath());
    process.setProcessEnvironment(environment);
#endif
}

QByteArray makeCoreConfig(const Subscription& subscription, int nodeIndex, const QNetworkProxy& proxy,
                          int localPort, bool tunSession, quint16 controlPort,
                          const QByteArray& controlKey, bool debug) {
    QJsonArray outbounds;
    const bool doubleProxy = proxy.type() == QNetworkProxy::HttpProxy;
    if (doubleProxy)
        outbounds.append(QJsonObject{{u"type"_s, u"http"_s},
                                     {u"tag"_s, u"upstream"_s},
                                     {u"server"_s, proxy.hostName()},
                                     {u"server_port"_s, proxy.port()},
                                     {u"username"_s, proxy.user()},
                                     {u"password"_s, proxy.password()}});
    for (qsizetype i = 0; i < subscription.nodes.size(); ++i) {
        auto node = subscription.nodes.at(i).outbound;
        node.insert(u"tag"_s, nodeTag(static_cast<int>(i)));
        if (doubleProxy)
            node.insert(u"detour"_s, u"upstream"_s);
        else
            node.remove(u"network"_s); // VLESS and Trojan can also carry UDP in TUN mode.
        outbounds.append(node);
    }
    QJsonArray inbounds;
    if (localPort)
        inbounds.append(QJsonObject{{u"type"_s, u"mixed"_s},
                                    {u"listen"_s, u"127.0.0.1"_s},
                                    {u"listen_port"_s, localPort},
                                    {u"set_system_proxy"_s, false}});
    const QJsonObject localDns{{u"type"_s, u"local"_s}, {u"tag"_s, u"system"_s}};
    QJsonObject dns{{u"servers"_s, QJsonArray{localDns}}};
    QJsonObject route{{u"final"_s, nodeTag(nodeIndex)}};
    if (doubleProxy)
        route.insert(u"rules"_s, QJsonArray{QJsonObject{{u"network"_s, u"udp"_s},
                                                      {u"action"_s, u"reject"_s}}});
    if (tunSession) {
        inbounds.append(QJsonObject{
            {u"type"_s, u"tun"_s}, {u"tag"_s, u"tun-in"_s},
            {u"address"_s, QJsonArray{u"198.19.255.1/30"_s, u"fdfe:dcba:9876::1/126"_s}},
            {u"mtu"_s, 1500}, {u"auto_route"_s, true}, {u"strict_route"_s, true},
            {u"dns_mode"_s, u"hijack"_s}});
        const QJsonObject bootstrap{{u"type"_s, u"https"_s}, {u"tag"_s, u"bootstrap"_s},
                                    {u"server"_s, u"1.1.1.1"_s}};
        auto throughNode = bootstrap;
        throughNode.insert(u"tag"_s, u"tunnel-dns"_s);
        throughNode.insert(u"detour"_s, nodeTag(nodeIndex));
        dns = {{u"servers"_s, QJsonArray{bootstrap, throughNode}}, {u"final"_s, u"tunnel-dns"_s}};
        route.insert(u"auto_detect_interface"_s, true);
        route.insert(u"default_domain_resolver"_s, u"bootstrap"_s);
        route.insert(u"rules"_s, QJsonArray{QJsonObject{{u"port"_s, 53}, {u"action"_s, u"hijack-dns"_s}}});
    }
    const QJsonObject control{{u"external_controller"_s, u"127.0.0.1:%1"_s.arg(controlPort)},
                              {u"secret"_s, QString::fromLatin1(controlKey)},
                              {u"access_control_allow_origin"_s, QJsonArray{u"http://127.0.0.1"_s}}};
    return QJsonDocument(QJsonObject{
                             {u"log"_s, QJsonObject{{u"level"_s, debug ? u"debug"_s : u"info"_s}}},
                             {u"dns"_s, dns},
                             {u"inbounds"_s, inbounds},
                             {u"outbounds"_s, outbounds},
                             {u"route"_s, route},
                             {u"experimental"_s, QJsonObject{{u"clash_api"_s, control}}},
                         })
        .toJson(QJsonDocument::Compact);
}

} // namespace

DoubleProxyController::DoubleProxyController(QObject* parent, Mode mode, DiagnosticLog* diagnostics)
    : QObject(parent), mode_(mode), diagnostics_(diagnostics), tunLock_(tunLockPath()) {
    if (mode_ == Mode::Tun)
        prepareTunProcess(core_);
    tunLock_.setStaleLockTime(0);
    configCheck_.setStandardOutputFile(QProcess::nullDevice());
    connect(&configCheck_, &QProcess::readyReadStandardError, this, [this] {
        checkLine_ = (checkLine_ + configCheck_.readAllStandardError()).right(4096);
    });
    connect(&configCheck_, &QProcess::started, this, [this] {
        if (configCheck_.write(coreConfig_) != coreConfig_.size())
            configCheck_.kill();
        configCheck_.closeWriteChannel();
    });
    connect(&configCheck_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
        deadline_.stop();
        inspectCoreLine(checkLine_ + configCheck_.readAllStandardError());
        checkLine_.clear();
        log(DiagnosticLog::Debug, tr("sing-box check: код выхода %1.").arg(code));
        if (state_ == State::Checking && exit == QProcess::NormalExit && code == 0) {
            startCore();
            return;
        }
        coreConfig_.clear();
        tunLock_.unlock();
        update(State::Idle, state_ == State::Stopping ? stopReason_ :
                   startupError(tr("sing-box отклонил конфигурацию TUN. Требуется sing-box 1.14.5.")),
               DiagnosticLog::Minimal);
    });
    connect(&configCheck_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            deadline_.stop();
            coreConfig_.clear();
            tunLock_.unlock();
            update(State::Idle, tr("Не удалось запустить %1: %2")
                       .arg(configCheck_.program(), configCheck_.errorString()), DiagnosticLog::Minimal);
        }
    });
    controlNetwork_.setProxy(QNetworkProxy::NoProxy);
    trafficTimer_.setInterval(1000);
    connect(&trafficTimer_, &QTimer::timeout, this, &DoubleProxyController::sampleTraffic);
    deadline_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        if (state_ == State::Downloading && reply_) {
            downloadTimedOut_ = true;
            reply_->abort();
        } else if (state_ == State::Checking) {
            const auto reason = tr("Время проверки конфигурации TUN истекло.");
            log(DiagnosticLog::Minimal, reason);
            stopCore(reason);
        } else if (state_ == State::Starting) {
            const auto reason = startupError(tr("sing-box не запустился за %1 с.").arg(StartupTimeout / 1000));
            log(DiagnosticLog::Minimal, reason);
            stopCore(reason);
        } else if (state_ == State::Stopping) {
            stopReason_ = tr("Ядро не остановилось штатно. Проверьте системное подключение.");
            core_.kill();
        }
    });
    core_.setStandardOutputFile(QProcess::nullDevice());
    connect(&core_, &QProcess::started, this, [this] {
        if (state_ == State::Stopping) {
            core_.kill();
            return;
        }
#ifdef Q_OS_WIN
        if (tunSession_) {
            tunJob_ = guardTunProcess(core_);
            if (!tunJob_) {
                stopCore(tr("Не удалось настроить безопасное завершение ядра TUN."));
                return;
            }
        }
#endif
        const auto written = core_.write(coreConfig_);
        const auto expected = coreConfig_.size();
        coreConfig_.clear();
        core_.closeWriteChannel();
        if (written != expected)
            stopCore(tr("Не удалось передать конфигурацию sing-box."));
        else
            configSent_ = true;
    });
    connect(&core_, &QProcess::readyReadStandardError, this, &DoubleProxyController::readCoreStatus);
    connect(&core_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            deadline_.stop();
            coreConfig_.clear();
            if (tunSession_)
                tunLock_.unlock();
            clearTests();
            update(State::Idle, state_ == State::Stopping ? stopReason_ :
                       tr("Не удалось запустить %1: %2").arg(core_.program(), core_.errorString()),
                   DiagnosticLog::Minimal);
        }
    });
    connect(&core_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
        readCoreStatus();
        inspectCoreLine(coreLine_);
        log(DiagnosticLog::Debug, tr("sing-box run: код выхода %1, состояние процесса %2.")
                .arg(code).arg(static_cast<int>(exit)));
#ifdef Q_OS_WIN
        releaseTunProcess(tunJob_);
        tunJob_ = nullptr;
#endif
        deadline_.stop();
        coreConfig_.clear();
        trafficTimer_.stop();
        endingSession_ = false;
        ++generation_;
        if (trafficReply_)
            trafficReply_->abort();
        clearTests();
        if (tunSession_)
            tunLock_.unlock();
        auto reason = tr("sing-box завершил работу.");
        if (state_ == State::Stopping) {
            reason = stopReason_;
            if (tunSession_ && configSent_ && (exit != QProcess::NormalExit || code != 0))
                reason = tr("Ядро TUN завершилось аварийно. Проверьте системное подключение.");
        } else if (state_ == State::Starting) {
            reason = startupError(tunSession_
                ? tr("Не удалось запустить TUN (код %1). Проверьте права и отключите другие VPN.").arg(code)
                : tr("sing-box завершился при запуске (код %1). Проверьте версию ядра и локальный порт.").arg(code));
        }
        if (hasSession() && trafficAvailable_) {
            const QLocale locale;
            trafficStatus_ = tr("За сеанс: ↓ %1 / ↑ %2")
                                 .arg(locale.formattedDataSize(downTotal_),
                                      locale.formattedDataSize(upTotal_));
            emit trafficChanged();
        }
        update(State::Idle, reason, state_ == State::Stopping && exit == QProcess::NormalExit && code == 0
                                       ? DiagnosticLog::Normal : DiagnosticLog::Minimal);
    });
}

DoubleProxyController::~DoubleProxyController() {
    configCheck_.disconnect(this);
    if (configCheck_.state() != QProcess::NotRunning) {
        configCheck_.kill();
        configCheck_.waitForFinished(1000);
    }
    core_.disconnect(this);
    if (core_.state() != QProcess::NotRunning) {
        if (!tunSession_ || !configSent_ || !stopTunProcess(core_) ||
            !core_.waitForFinished(ShutdownTimeout)) {
            core_.kill();
            core_.waitForFinished(2000);
        }
    }
#ifdef Q_OS_WIN
    releaseTunProcess(tunJob_);
#endif
}

bool DoubleProxyController::busy() const { return state_ != State::Idle && !running(); }

bool DoubleProxyController::running() const { return state_ == State::Running; }

QString DoubleProxyController::status() const { return status_; }

QStringList DoubleProxyController::latency() const { return latency_; }
bool DoubleProxyController::testing() const { return !testQueue_.isEmpty() || activeTests_ > 0; }
QString DoubleProxyController::traffic() const { return trafficStatus_; }
bool DoubleProxyController::tunAvailable() const { return tunSupported(); }
bool DoubleProxyController::tunAuthorized() const { return tunPermitted(); }
bool DoubleProxyController::connecting() const {
    return tunSession_ && (state_ == State::Checking || state_ == State::Starting);
}
bool DoubleProxyController::hasSession() const { return tunSession_ || localPort_; }
bool DoubleProxyController::checkBundledCore() {
    const auto executable = bundledCore();
    if (executable.isEmpty()) {
        qWarning("Bundled sing-box was not found. Reinstall SUNLENS from its release package.");
        return false;
    }
    QProcess process;
    configureCoreProcess(process, executable);
    process.setArguments({u"version"_s});
    process.start(QProcess::ReadOnly);
    if (!process.waitForFinished(5000)) {
        qWarning().noquote() << "Unable to run" << executable << ':' << process.errorString();
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1000);
        }
        return false;
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 ||
        !process.readAllStandardOutput().contains("sing-box version 1.14.5")) {
        qWarning().noquote() << executable << "did not report sing-box 1.14.5; exit code:" << process.exitCode();
        return false;
    }
    return true;
}
QString DoubleProxyController::stoppedStatus() const {
    return tunSession_ ? tr("TUN отключён.") : tr("Локальный прокси остановлен.");
}

QStringList DoubleProxyController::nodes() const {
    QStringList names;
    for (const auto& node : subscription_.nodes)
        names.append(node.label);
    return names;
}

void DoubleProxyController::log(DiagnosticLog::Level level, const QString& message) const {
    if (diagnostics_)
        diagnostics_->record(level, mode_ == Mode::Tun ? u"TUN"_s : tr("Двойной прокси"), message);
}

void DoubleProxyController::update(State state, const QString& status, DiagnosticLog::Level level) {
    state_ = state;
    status_ = status;
    log(level, state == State::Running ? tr("Соединение запущено.") : status);
    if (state == State::Idle && hasSession() && !trafficAvailable_ && !trafficStatus_.isEmpty()) {
        trafficStatus_.clear();
        emit trafficChanged();
    }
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
        update(State::Idle, tr("Введите HTTPS-ссылку на подписку."), DiagnosticLog::Minimal);
        return;
    }
    if (mode_ == Mode::DoubleProxy) {
        const auto normalized = normalizedProxyHost(host);
        if (normalized.isEmpty() || port < 1 || port > 65535 ||
            (username.isEmpty() && !password.isEmpty())) {
            update(State::Idle, tr("Проверьте адрес, порт и данные входа HTTP-прокси."), DiagnosticLog::Minimal);
            return;
        }
        upstream_ = QNetworkProxy(QNetworkProxy::HttpProxy, normalized, static_cast<quint16>(port),
                                  username, password);
    } else {
        upstream_ = QNetworkProxy(QNetworkProxy::NoProxy);
    }
    const auto request = subscriptionRequest(url);
    if (request.rawHeader("X-HWID").isEmpty()) {
        update(State::Idle, tr("Не удалось получить постоянный идентификатор устройства (HWID)."),
               DiagnosticLog::Minimal);
        return;
    }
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
    update(State::Downloading, mode_ == Mode::Tun ? tr("Загружаем подписку напрямую…")
                                                  : tr("Загружаем подписку через HTTP-прокси…"));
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
    log(DiagnosticLog::Debug, tr("Загрузка подписки: HTTP %1, код Qt Network %2.")
            .arg(code).arg(static_cast<int>(reply->error())));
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
        status = mode_ == Mode::Tun ? tr("Не удалось загрузить подписку напрямую.")
                                    : tr("Не удалось загрузить подписку через HTTP-прокси.");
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
    update(State::Idle, status, subscription_.nodes.isEmpty() ? DiagnosticLog::Minimal : DiagnosticLog::Normal);
}

void DoubleProxyController::start(int nodeIndex, int localPort) {
    if (state_ != State::Idle || nodeIndex < 0 || nodeIndex >= subscription_.nodes.size())
        return;
    if (mode_ == Mode::Tun) {
        if (!tunAvailable() || !tunAuthorized()) {
            update(State::Idle, tr("Для запуска TUN нужны права администратора."), DiagnosticLog::Minimal);
            return;
        }
#ifdef Q_OS_LINUX
        if (!QFileInfo::exists(u"/dev/net/tun"_s)) {
            update(State::Idle, tr("Нет /dev/net/tun. Включите модуль ядра командой sudo modprobe tun "
                                   "или предоставьте контейнеру устройство TUN."), DiagnosticLog::Minimal);
            return;
        }
#endif
        launchCore(nodeIndex, 0, true);
        return;
    }
    if (localPort < 1 || localPort > 65535) {
        update(State::Idle, tr("Введите локальный порт от 1 до 65535."), DiagnosticLog::Minimal);
        return;
    }
    launchCore(nodeIndex, localPort);
}

void DoubleProxyController::launchCore(int nodeIndex, int localPort, bool tunSession) {
    const auto executable = coreExecutable(tunSession);
    if (executable.isEmpty()) {
        clearTests();
#ifdef Q_OS_WIN
        const auto hint = tr("Не найден sing-box.exe. Переустановите SUNLENS официальным установщиком x64.");
#else
        const auto hint = tr("Не найден sing-box. Установите официальный пакет SUNLENS .deb с ядром "
                             "или установите sing-box 1.14.5 в /usr/local/bin или /usr/bin.");
#endif
        update(State::Idle, hint, DiagnosticLog::Minimal);
        return;
    }
    QTcpServer portPicker;
    if (!portPicker.listen(QHostAddress::LocalHost)) {
        clearTests();
        update(State::Idle, tr("Не удалось выделить порт управления на 127.0.0.1: %1")
                   .arg(portPicker.errorString()), DiagnosticLog::Minimal);
        return;
    }
    // Keep the first reservation open while choosing again if it matches the mixed port.
    QTcpServer alternatePort;
    if (portPicker.serverPort() == localPort && !alternatePort.listen(QHostAddress::LocalHost)) {
        clearTests();
        update(State::Idle, tr("Не удалось выделить запасной порт управления на 127.0.0.1: %1")
                   .arg(alternatePort.errorString()), DiagnosticLog::Minimal);
        return;
    }
    if (tunSession && !tunLock_.tryLock()) {
        update(State::Idle, tunLock_.error() == QLockFile::LockFailedError
                                ? tr("TUN уже запущен в другом окне SUNLENS.")
                                : tr("Не удалось заблокировать повторный запуск TUN: %1").arg(tunLockPath()),
               DiagnosticLog::Minimal);
        return;
    }
    controlPort_ = alternatePort.isListening() ? alternatePort.serverPort() : portPicker.serverPort();
    controlKey_ = QUuid::createUuid().toByteArray(QUuid::Id128);
    ++generation_;
    localPort_ = localPort;
    tunSession_ = tunSession;
    configSent_ = false;
    if (hasSession()) {
        activeNode_ = subscription_.nodes.at(nodeIndex).label;
        downTotal_ = upTotal_ = previousSample_ = 0;
        trafficAvailable_ = false;
        trafficStatus_ = tr("Ожидание счётчиков трафика…");
        emit trafficChanged();
    }
    coreLine_.clear();
    checkLine_.clear();
    coreErrorHint_.clear();
    log(DiagnosticLog::Debug, tr("Ядро: %1; локальный порт управления: %2.").arg(executable).arg(controlPort_));
    coreConfig_ = makeCoreConfig(subscription_, nodeIndex, upstream_, localPort_, tunSession_,
                                 controlPort_, controlKey_,
                                 diagnostics_ && diagnostics_->level() == DiagnosticLog::Debug);
    configureCoreProcess(core_, executable);
    portPicker.close();
    alternatePort.close();
    if (tunSession_) {
        deadline_.start(StartupTimeout);
        state_ = State::Checking;
        status_ = tr("Проверяем конфигурацию TUN…");
        log(DiagnosticLog::Normal, status_);
        configureCoreProcess(configCheck_, executable);
        configCheck_.setArguments({u"check"_s, u"--disable-color"_s, u"-c"_s, u"stdin"_s});
        configCheck_.start();
        if (state_ == State::Checking)
            emit changed();
    } else {
        startCore();
    }
}

void DoubleProxyController::startCore() {
    const auto message = tunSession_ ? tr("Подключаем TUN…")
                       : localPort_  ? tr("Запускаем локальный прокси…")
                                     : tr("Запускаем проверку узлов…");
    deadline_.start(StartupTimeout);
    core_.setArguments({u"run"_s, u"--disable-color"_s, u"-c"_s, u"stdin"_s});
    state_ = State::Starting;
    status_ = message;
    log(DiagnosticLog::Normal, status_);
    core_.start();
    if (state_ == State::Starting)
        emit changed();
}

void DoubleProxyController::readCoreStatus() {
    const auto data = core_.readAllStandardError();
    if (data.isEmpty())
        return;
    coreLine_ += data;
    const auto lines = coreLine_.split('\n');
    coreLine_ = lines.constLast().right(4096);
    for (qsizetype i = 0; i + 1 < lines.size(); ++i) {
        inspectCoreLine(lines.at(i));
        if (state_ == State::Starting && core_.state() == QProcess::Running &&
            lines.at(i).contains(" sing-box started (")) {
            deadline_.stop();
            if (hasSession()) {
                trafficClock_.start();
                trafficTimer_.start();
                update(State::Running, tunSession_
                    ? tr("Интерфейс TUN запущен. Активный узел: %1").arg(activeNode_)
                    : tr("Локальный прокси HTTP / SOCKS5: 127.0.0.1:%1\nАктивный узел: %2")
                          .arg(localPort_).arg(activeNode_));
                sampleTraffic();
            } else {
                update(State::Testing, tr("Проверяем задержку узлов…"));
                dispatchTests();
            }
        }
    }
}

void DoubleProxyController::inspectCoreLine(const QByteArray& line) {
    const auto text = line.toLower();
    // Core output can contain subscription credentials, target addresses or config fragments.
    // Translate known failures; never copy raw stderr into diagnostics.
    QString hint;
    if (text.contains("address already in use")) {
        hint = localPort_ ? tr("Локальный порт %1 или порт управления уже занят.").arg(localPort_)
                          : tr("Порт управления уже занят. Повторите подключение.");
    } else if (text.contains("permission denied") || text.contains("operation not permitted") ||
               text.contains("access is denied") || text.contains("requires elevation")) {
        hint = tr("ОС отказала в доступе. Проверьте права администратора и доступ к устройству TUN.");
    } else if (text.contains("wintun.dll") || text.contains("libcronet")) {
        hint = tr("Не удалось загрузить библиотеку ядра (Wintun или Cronet). Переустановите SUNLENS.");
    } else if (text.contains("unknown field") || text.contains("unknown outbound type")) {
        hint = tr("Ядро не поддерживает поле или тип узла. Проверьте, что используется sing-box 1.14.5.");
    } else if (text.contains("connection refused")) {
        hint = tr("Удалённый сервер отклонил соединение. Проверьте узел и его порт.");
    } else if (text.contains("no such host") || text.contains("name resolution")) {
        hint = tr("Не удалось разрешить сетевое имя. Проверьте подключение и доступность DNS.");
    } else if (text.contains("certificate") && (text.contains("x509") || text.contains("tls"))) {
        hint = tr("Ошибка доверия сертификату TLS. Проверьте время системы и настройки узла.");
    } else if (text.contains("missing default interface") || text.contains("network is unreachable")) {
        hint = tr("Нет доступного маршрута. Проверьте интернет-подключение и другие VPN.");
    }
    if (!hint.isEmpty() && hint != coreErrorHint_) {
        coreErrorHint_ = hint;
        log(DiagnosticLog::Minimal, hint);
    } else if (hint.isEmpty() && (line.startsWith("ERROR") || line.startsWith("FATAL"))) {
        log(DiagnosticLog::Debug, tr("Ядро сообщило об ошибке без распознанной причины."));
    }
}

QString DoubleProxyController::startupError(const QString& fallback) const {
    return coreErrorHint_.isEmpty() ? fallback : fallback + u"\n"_s + coreErrorHint_;
}

void DoubleProxyController::stopCore(const QString& reason) {
    deadline_.stop();
    stopReason_ = reason;
    update(State::Stopping, tunSession_ ? tr("Отключаем TUN…") : tr("Останавливаем локальный прокси…"));
    if (configCheck_.state() != QProcess::NotRunning) {
        configCheck_.kill();
        return;
    }
    if (tunSession_ && configSent_ && core_.state() == QProcess::Running && stopTunProcess(core_)) {
        deadline_.start(ShutdownTimeout);
        return;
    }
    if (tunSession_ && configSent_)
        stopReason_ = tr("Не удалось штатно отключить TUN. Проверьте системное подключение.");
    core_.kill();
}

void DoubleProxyController::stop() {
    if (state_ == State::Running && !endingSession_) {
        endingSession_ = true;
        stopReason_ = stoppedStatus();
        trafficTimer_.stop();
        update(State::Stopping, tunSession_ ? tr("Отключаем TUN…") : tr("Останавливаем локальный прокси…"));
        sampleTraffic();
    } else if (state_ == State::Starting || state_ == State::Testing || state_ == State::Checking) {
        stopCore(stoppedStatus());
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
            stopCore(stoppedStatus());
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
            log(DiagnosticLog::Debug, tr("Проверка узла №%1: %2 мс, код Qt Network %3.")
                    .arg(index + 1).arg(delay).arg(static_cast<int>(reply->error())));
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
