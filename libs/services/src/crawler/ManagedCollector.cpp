#include "crawler/ManagedCollector.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>

#ifdef Q_OS_MACOS
#include <cerrno>
#include <csignal>
#include <libproc.h>
#elif defined(Q_OS_WIN)
#include <QScopeGuard>
#include <string>
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace darkeye
{
namespace
{

QFileInfo configuredExecutableFile(const QString &path)
{
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty()) return {};
    return QFileInfo(QDir(QCoreApplication::applicationDirPath()), trimmed);
}

QString executablePath(const QString &path)
{
    if (path.isEmpty()) return {};
    const QFileInfo file(path);
    const QString canonical = file.canonicalFilePath();
    return canonical.isEmpty() ? QDir::cleanPath(file.absoluteFilePath()) : canonical;
}

QList<qint64> runningProcessIds()
{
    QList<qint64> pids;
#ifdef Q_OS_MACOS
    const int count = proc_listallpids(nullptr, 0);
    if (count <= 0) return pids;
    QList<pid_t> buffer(count + 32);
    while (true) {
        const int bytes = static_cast<int>(buffer.size() * sizeof(pid_t));
        const int listed = proc_listallpids(buffer.data(), bytes);
        if (listed < 0) return {};
        if (listed < buffer.size()) {
            pids.reserve(listed);
            for (int i = 0; i < listed; ++i)
                pids.append(buffer.at(i));
            break;
        }
        buffer.resize(buffer.size() * 2);
    }
#elif defined(Q_OS_WIN)
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return pids;
    const auto close = qScopeGuard([snapshot] { CloseHandle(snapshot); });
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            pids.append(entry.th32ProcessID);
        } while (Process32NextW(snapshot, &entry));
        if (GetLastError() != ERROR_NO_MORE_FILES) return {};
    }
#endif
    return pids;
}

template<typename Matches>
ManagedCollector::StopResult killMatchingProcess(qint64 pid, Matches matches)
{
    using Result = ManagedCollector::StopResult;
#ifdef Q_OS_MACOS
    char path[PROC_PIDPATHINFO_MAXSIZE];
    const auto processId = static_cast<pid_t>(pid);
    if (proc_pidpath(processId, path, sizeof(path)) <= 0 || !matches(QFile::decodeName(path)))
        return Result::NotFound;
    if (::kill(processId, SIGKILL) == 0) return Result::Stopped;
    return errno == ESRCH ? Result::NotFound : Result::Failed;
#elif defined(Q_OS_WIN)
    const auto processId = static_cast<DWORD>(pid);
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process) return Result::NotFound;
    const auto close = qScopeGuard([process] { CloseHandle(process); });
    std::wstring path(32768, L'\0');
    DWORD length = static_cast<DWORD>(path.size());
    if (!QueryFullProcessImageNameW(process, 0, path.data(), &length)
        || !matches(QString::fromWCharArray(path.data(), length)))
        return Result::NotFound;
    const HANDLE target = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, processId);
    if (!target) return Result::Failed;
    const auto closeTarget = qScopeGuard([target] { CloseHandle(target); });
    TerminateProcess(target, 1);
    return WaitForSingleObject(target, 1000) == WAIT_OBJECT_0 ? Result::Stopped : Result::Failed;
#endif
}

} // namespace

ManagedCollector::ManagedCollector(QObject *parent) : QObject(parent), m_process(new QProcess(this))
{
    connect(m_process, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError) { emit failed(m_process->errorString()); });
    connect(m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int, QProcess::ExitStatus) { emit stopped(); });
}

ManagedCollector::~ManagedCollector()
{
    stop();
}

bool ManagedCollector::start(const QString &executable, QString *errorMessage)
{
    if (isRunning()) return true;
    const QFileInfo file = configuredExecutableFile(executable);
    if (file.filePath().isEmpty() || !file.exists() || !file.isFile())
    {
        if (errorMessage != nullptr)
            *errorMessage = QStringLiteral("Collector executable does not exist: %1").arg(file.filePath());
        return false;
    }
    m_process->setProgram(file.absoluteFilePath());
    m_process->setArguments({});
    m_process->setWorkingDirectory(file.absolutePath());
#ifdef Q_OS_WIN
    m_process->setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments *arguments) {
            arguments->flags |= CREATE_NEW_CONSOLE;
            auto *startupInfo = reinterpret_cast<STARTUPINFOW *>(arguments->startupInfo);
            startupInfo->dwFlags &= ~STARTF_USESTDHANDLES;
            startupInfo->dwFlags |= STARTF_USESHOWWINDOW;
            startupInfo->wShowWindow = SW_SHOWMINNOACTIVE;
        });
#endif
    m_process->start();
    if (!m_process->waitForStarted(5000))
    {
        if (errorMessage != nullptr) *errorMessage = m_process->errorString();
        return false;
    }
    emit started(m_process->processId());
    return true;
}

bool ManagedCollector::startDetached(const QString &executable)
{
    const QFileInfo file = configuredExecutableFile(executable);
    qint64 pid = 0;
    if (!file.isFile()
        || !QProcess::startDetached(file.absoluteFilePath(), {}, file.absolutePath(), &pid))
        return false;
    m_detachedExecutables.insert(pid, executablePath(file.absoluteFilePath()));
    return true;
}

ManagedCollector::StopResult ManagedCollector::stopRunning(const QString &configuredExecutable)
{
    bool stopped = false;
    bool failed = false;
    const qint64 managedPid = m_process->processId();
    if (isRunning()) {
        m_process->kill();
        if (isRunning()) m_process->waitForFinished(1000);
        stopped = !isRunning();
        failed = !stopped;
    }

    const QString configuredPath = executablePath(configuredExecutableFile(configuredExecutable).filePath());
    if (!configuredPath.isEmpty() || !m_detachedExecutables.isEmpty()) {
        const auto pids = runningProcessIds();
        failed |= pids.isEmpty();
        QHash<qint64, QString> remainingDetachedExecutables;
        const qint64 ownPid = QCoreApplication::applicationPid();
        for (const qint64 pid : pids) {
            if (pid <= 0 || pid == ownPid || pid == managedPid) continue;
            const QString detachedPath = m_detachedExecutables.value(pid);
            if (configuredPath.isEmpty() && detachedPath.isEmpty()) continue;
            const auto result = killMatchingProcess(pid, [&](const QString &path) {
                const QString actual = executablePath(path);
#ifdef Q_OS_WIN
                constexpr auto pathCase = Qt::CaseInsensitive;
#else
                constexpr auto pathCase = Qt::CaseSensitive;
#endif
                return !actual.isEmpty() && (actual.compare(configuredPath, pathCase) == 0
                                            || actual.compare(detachedPath, pathCase) == 0);
            });
            if (result == StopResult::Failed && !detachedPath.isEmpty())
                remainingDetachedExecutables.insert(pid, detachedPath);
            stopped |= result == StopResult::Stopped;
            failed |= result == StopResult::Failed;
        }
        if (!pids.isEmpty()) m_detachedExecutables.swap(remainingDetachedExecutables);
    }

    if (failed) return StopResult::Failed;
    return stopped ? StopResult::Stopped : StopResult::NotFound;
}

void ManagedCollector::stop(int gracefulTimeoutMilliseconds)
{
    if (!isRunning()) return;
    m_process->terminate();
    if (m_process->waitForFinished(qMax(1, gracefulTimeoutMilliseconds))) return;
#ifdef Q_OS_WIN
    QProcess::execute(QStringLiteral("taskkill"),
                      {QStringLiteral("/PID"), QString::number(m_process->processId()),
                       QStringLiteral("/T"), QStringLiteral("/F")});
#else
    m_process->kill();
#endif
    m_process->waitForFinished(1000);
}

bool ManagedCollector::isRunning() const noexcept
{
    return m_process->state() != QProcess::NotRunning;
}

QString collectorBridgeUrl(const QUrl &workApi)
{
    QUrl result = workApi;
    QString path = result.path();
    const QString suffix = QStringLiteral("/api/v1/work");
    if (path.endsWith(suffix)) path.chop(suffix.size());
    else path.clear();
    result.setPath(path);
    result.setQuery({});
    result.setFragment({});
    QString url = result.toString();
    while (url.endsWith(u'/')) url.chop(1);
    return url;
}

QUrl collectorProbeUrl(const QUrl &workApi)
{
    QUrl endpoint(collectorBridgeUrl(workApi));
    endpoint.setPath(endpoint.path() + QStringLiteral("/api/v1/exist"));
    return endpoint;
}

ManagedCollector &collectorRuntime()
{
    static QPointer<ManagedCollector> runtime;
    if (!runtime) runtime = new ManagedCollector(QCoreApplication::instance());
    return *runtime;
}

} // namespace darkeye
