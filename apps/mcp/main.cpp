#include "StdioMcpServer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStringList>

#include <cstdio>

#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif

namespace
{

QString endpointFileFromArguments(const QStringList &arguments)
{
    for (int index = 1; index < arguments.size(); ++index) {
        const QString &argument = arguments.at(index);
        if (argument == QStringLiteral("--endpoint-file") && index + 1 < arguments.size())
            return arguments.at(index + 1);
        if (argument.startsWith(QStringLiteral("--endpoint-file=")))
            return argument.mid(QStringLiteral("--endpoint-file=").size());
    }
    return qEnvironmentVariable("DARKEYE_MCP_ENDPOINT_FILE").trimmed();
}

void printUsage()
{
    std::fprintf(stderr,
                 "Usage: darkeye-mcp --endpoint-file <protected-endpoint.json>\n"
                 "The endpoint file path is copied from DarkEye settings; do not pass tokens.\n");
}

} // namespace

int main(int argc, char *argv[])
{
#ifdef Q_OS_WIN
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    QCoreApplication application(argc, argv);
    application.setApplicationName(QStringLiteral("darkeye-mcp"));
    application.setApplicationVersion(QStringLiteral("1.3.1"));

    const QStringList arguments = QCoreApplication::arguments();
    if (arguments.contains(QStringLiteral("--help")) || arguments.contains(QStringLiteral("-h"))) {
        printUsage();
        return 0;
    }
    const QString endpointFile = endpointFileFromArguments(arguments);
    if (endpointFile.trimmed().isEmpty()) {
        std::fprintf(stderr,
                     "darkeye-mcp: missing --endpoint-file. Copy the MCP client configuration "
                     "from DarkEye settings.\n");
        return 2;
    }
    std::fprintf(stderr, "darkeye-mcp: starting with explicit endpoint configuration\n");
    std::fflush(stderr);

    darkeye::StdioMcpServer server(endpointFile);
    const QByteArray toolTimeout = qgetenv("DARKEYE_MCP_TOOL_TIMEOUT_MS");
    if (!toolTimeout.isEmpty()) {
        bool ok = false;
        const int timeoutMs = toolTimeout.toInt(&ok);
        if (ok && timeoutMs > 0)
            server.setToolTimeoutMs(timeoutMs);
    }
    QObject::connect(&server, &darkeye::StdioMcpServer::finished, &application,
                     &QCoreApplication::quit);
    server.start();
    const int exitCode = application.exec();
    server.stop();
    return exitCode;
}
