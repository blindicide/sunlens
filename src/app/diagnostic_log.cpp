#include "diagnostic_log.hpp"

#include <QDateTime>
#include <QSettings>

using namespace Qt::StringLiterals;

namespace sunlens {

DiagnosticLog::DiagnosticLog(QObject* parent)
    : QObject(parent),
      level_(qBound<int>(Minimal, QSettings().value(u"diagnostics/level"_s, Minimal).toInt(), Debug)) {}

int DiagnosticLog::level() const { return level_; }
QString DiagnosticLog::text() const { return entries_.join(u'\n'); }

void DiagnosticLog::setLevel(int level) {
    if (level < Minimal || level > Debug || level == level_)
        return;
    level_ = level;
    QSettings().setValue(u"diagnostics/level"_s, level_);
    emit levelChanged();
}

void DiagnosticLog::record(Level level, const QString& source, const QString& message) {
    if (level > level_ || message.isEmpty())
        return;
    if (entries_.size() == 200)
        entries_.removeFirst();
    entries_.append(u"%1 [%2] %3"_s.arg(QTime::currentTime().toString(u"HH:mm:ss"_s),
                                        source, message.simplified().left(500)));
    emit textChanged();
}

void DiagnosticLog::clear() {
    entries_.clear();
    emit textChanged();
}

} // namespace sunlens
