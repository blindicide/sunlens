#pragma once

#include <QObject>
#include <QStringList>

namespace sunlens {

class DiagnosticLog final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int level READ level WRITE setLevel NOTIFY levelChanged)
    Q_PROPERTY(QString text READ text NOTIFY textChanged)

  public:
    enum Level { Minimal, Normal, Debug };

    explicit DiagnosticLog(QObject* parent = nullptr);
    int level() const;
    QString text() const;
    void setLevel(int level);
    void record(Level level, const QString& source, const QString& message);
    Q_INVOKABLE void clear();

  signals:
    void levelChanged();
    void textChanged();

  private:
    int level_;
    QStringList entries_;
};

} // namespace sunlens
