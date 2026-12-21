#pragma once

#include "diagnostic_log.hpp"
#include "subscription.hpp"

#include <QElapsedTimer>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QPointer>
#include <QProcess>
#include <QQueue>
#include <QStringList>
#include <QTimer>

class QNetworkReply;

namespace sunlens {

class DoubleProxyController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QStringList nodes READ nodes NOTIFY nodesChanged)
    Q_PROPERTY(QStringList latency READ latency NOTIFY latencyChanged)
    Q_PROPERTY(bool testing READ testing NOTIFY latencyChanged)
    Q_PROPERTY(QString traffic READ traffic NOTIFY trafficChanged)
    Q_PROPERTY(bool tunAvailable READ tunAvailable CONSTANT)
    Q_PROPERTY(bool tunAuthorized READ tunAuthorized CONSTANT)
    Q_PROPERTY(bool connecting READ connecting NOTIFY changed)

  public:
    enum class Mode { DoubleProxy, Tun };
    explicit DoubleProxyController(QObject* parent = nullptr, Mode mode = Mode::DoubleProxy,
                                   DiagnosticLog* diagnostics = nullptr);
    ~DoubleProxyController() override;

    [[nodiscard]] bool busy() const;
    [[nodiscard]] bool running() const;
    [[nodiscard]] QString status() const;
    [[nodiscard]] QStringList nodes() const;
    [[nodiscard]] QStringList latency() const;
    [[nodiscard]] bool testing() const;
    [[nodiscard]] QString traffic() const;
    [[nodiscard]] bool tunAvailable() const;
    [[nodiscard]] bool tunAuthorized() const;
    [[nodiscard]] bool connecting() const;
    [[nodiscard]] static bool checkBundledCore();

    Q_INVOKABLE static bool validSubscriptionLink(const QString& link);
    Q_INVOKABLE void load(const QString& link, const QString& host, int port,
                          const QString& username, const QString& password);
    Q_INVOKABLE void clearSubscription();
    Q_INVOKABLE void start(int nodeIndex, int localPort);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void testLatency(int nodeIndex);
    Q_INVOKABLE void testAllLatencies();

  signals:
    void changed();
    void nodesChanged();
    void latencyChanged();
    void trafficChanged();

  private:
    enum class State { Idle, Downloading, Checking, Starting, Running, Testing, Stopping };
    void update(State state, const QString& status, DiagnosticLog::Level level = DiagnosticLog::Normal);
    void log(DiagnosticLog::Level level, const QString& message) const;
    void inspectCoreLine(const QByteArray& line);
    QString startupError(const QString& fallback) const;
    void collectBody(QNetworkReply* reply);
    void finishDownload(QNetworkReply* reply);
    void readCoreStatus();
    void launchCore(int nodeIndex, int localPort, bool tunSession = false);
    void startCore();
    void stopCore(const QString& reason);
    [[nodiscard]] bool hasSession() const;
    [[nodiscard]] QString stoppedStatus() const;
    void queueTests(const QList<int>& nodes);
    void dispatchTests();
    void clearTests();
    void sampleTraffic();
    [[nodiscard]] QNetworkRequest coreRequest(const QString& path, int timeout) const;

    State state_ = State::Idle;
    const Mode mode_;
    DiagnosticLog* const diagnostics_;
    QString status_;
    QString stopReason_;
    Subscription subscription_;
    QNetworkProxy upstream_;
    QPointer<QNetworkReply> reply_;
    QByteArray body_;
    bool tooLarge_ = false;
    bool downloadTimedOut_ = false;
    QProcess core_;
    QProcess configCheck_;
    QLockFile tunLock_;
    QTimer deadline_;
    QByteArray coreConfig_;
    QByteArray coreLine_;
    QByteArray checkLine_;
    QString coreErrorHint_;
    int localPort_ = 0;
    bool tunSession_ = false;
    bool configSent_ = false;
#ifdef Q_OS_WIN
    void* tunJob_ = nullptr;
#endif
    QString activeNode_;
    quint16 controlPort_ = 0;
    QByteArray controlKey_;
    QNetworkAccessManager controlNetwork_;
    QQueue<int> testQueue_;
    int activeTests_ = 0;
    quint64 generation_ = 0;
    QStringList latency_;
    QTimer trafficTimer_;
    QPointer<QNetworkReply> trafficReply_;
    QElapsedTimer trafficClock_;
    qint64 downTotal_ = 0;
    qint64 upTotal_ = 0;
    qint64 previousSample_ = 0;
    bool trafficAvailable_ = false;
    bool endingSession_ = false;
    QString trafficStatus_;
};

} // namespace sunlens
