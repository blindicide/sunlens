#include "tun_platform.hpp"

#include <QCoreApplication>

#ifdef Q_OS_WIN
#include <QDir>
#include <QFileInfo>
#include <qt_windows.h>
#elif defined(Q_OS_LINUX)
#include <csignal>
#include <sys/prctl.h>
#include <unistd.h>
#endif

namespace sunlens {

bool tunSupported() {
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    return true;
#else
    return false;
#endif
}

bool tunPermitted() {
#ifdef Q_OS_WIN
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    const bool elevated = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation),
                                              &size) && elevation.TokenIsElevated;
    CloseHandle(token);
    return elevated;
#elif defined(Q_OS_LINUX)
    return geteuid() == 0;
#else
    return false;
#endif
}

void prepareTunProcess(QProcess& process) {
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        // A private console lets us send a graceful Ctrl+C to just this core.
        args->flags &= ~(CREATE_NO_WINDOW | DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP);
        args->flags |= CREATE_NEW_CONSOLE;
        args->startupInfo->dwFlags |= STARTF_USESHOWWINDOW;
        args->startupInfo->wShowWindow = SW_HIDE;
    });
#elif defined(Q_OS_LINUX)
    const auto parent = getpid();
    process.setChildProcessModifier([parent] {
        if (prctl(PR_SET_PDEATHSIG, SIGTERM) != 0 || getppid() != parent)
            _exit(125);
    });
#else
    Q_UNUSED(process);
#endif
}

bool stopTunProcess(QProcess& process) {
#ifdef Q_OS_WIN
    return QProcess::startDetached(QCoreApplication::applicationFilePath(),
                                   {QStringLiteral("--signal-tun-console"),
                                    QString::number(process.processId())});
#else
    process.terminate();
    return true;
#endif
}

#ifdef Q_OS_WIN
void* guardTunProcess(const QProcess& process) {
    const auto job = CreateJobObjectW(nullptr, nullptr);
    if (!job)
        return nullptr;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    const auto child = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE,
                                   static_cast<DWORD>(process.processId()));
    const bool assigned = child &&
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) &&
        AssignProcessToJobObject(job, child);
    if (child)
        CloseHandle(child);
    if (assigned)
        return job;
    CloseHandle(job);
    return nullptr;
}

void releaseTunProcess(void* guard) {
    if (guard)
        CloseHandle(guard);
}

int signalTunConsole(const char* pid) {
    bool ok = false;
    const auto target = QByteArray(pid).toUInt(&ok);
    if (!ok || !target)
        return 1;
    // Keep the process object alive while validating the image and attaching.
    const auto child = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, target);
    if (!child)
        return 1;
    QString image(32768, Qt::Uninitialized);
    QString self(32768, Qt::Uninitialized);
    DWORD imageLength = static_cast<DWORD>(image.size());
    const auto selfLength = GetModuleFileNameW(nullptr, reinterpret_cast<wchar_t*>(self.data()),
                                               static_cast<DWORD>(self.size()));
    bool sent = false;
    if (selfLength > 0 && selfLength < self.size() &&
        QueryFullProcessImageNameW(child, 0, reinterpret_cast<wchar_t*>(image.data()), &imageLength)) {
        const auto directory = QFileInfo(self.left(selfLength)).absoluteDir();
        const auto expected = directory.filePath(QStringLiteral("cores/sing-box/sing-box.exe"));
        if (QDir::fromNativeSeparators(image.left(imageLength)).compare(expected, Qt::CaseInsensitive) == 0) {
            FreeConsole();
            if (AttachConsole(target)) {
                sent = SetConsoleCtrlHandler(nullptr, TRUE) && GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0);
                FreeConsole();
            }
        }
    }
    CloseHandle(child);
    return sent ? 0 : 1;
}
#endif

} // namespace sunlens
