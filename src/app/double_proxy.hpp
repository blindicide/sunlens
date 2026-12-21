#pragma once

#include "subscription.hpp"

#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QPointer>
#include <QProcess>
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

  public:
    explicit DoubleProxyController(QObject* parent = nullptr);
    ~DoubleProxyController() override;

    [[nodiscard]] bool busy() const;
    [[nodiscard]] bool running() const;
    [[nodiscard]] QString status() const;
    [[nodiscard]] QStringList nodes() const;

    Q_INVOKABLE void load(const QString& link, const QString& host, int port,
                          const QString& username, const QString& password);
    Q_INVOKABLE void clearSubscription();
    Q_INVOKABLE void start(int nodeIndex, int localPort);
    Q_INVOKABLE void stop();

  signals:
    void changed();
    void nodesChanged();

  private:
    enum class State { Idle, Downloading, Starting, Running, Stopping };
    void update(State state, const QString& status);
    void collectBody(QNetworkReply* reply);
    void finishDownload(QNetworkReply* reply);
    void readCoreStatus();
    void stopCore(const QString& reason);

    State state_ = State::Idle;
    QString status_;
    QString stopReason_;
    Subscription subscription_;
    QNetworkProxy upstream_;
    QPointer<QNetworkReply> reply_;
    QByteArray body_;
    bool tooLarge_ = false;
    bool downloadTimedOut_ = false;
    QProcess core_;
    QTimer deadline_;
    QByteArray coreConfig_;
    QByteArray coreLine_;
    int localPort_ = 0;
};

} // namespace sunlens
