#pragma once

#include <QProcess>

namespace sunlens {

bool tunSupported();
bool tunPermitted();
void prepareTunProcess(QProcess& process);
bool stopTunProcess(QProcess& process);

#ifdef Q_OS_WIN
void* guardTunProcess(const QProcess& process);
void releaseTunProcess(void* guard);
int signalTunConsole(const char* pid);
#endif

} // namespace sunlens
