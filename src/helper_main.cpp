// kook-helper: the narrow, ptrace-capable half of kook. It never parses a
// game, it only reads and writes the memory of processes its own user owns.

#include <QCoreApplication>
#include <QTimer>

#include "helperserver.h"

#include <cstdio>

int main(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("kook-helper"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));

    QString socketPath, nonce;
    const QStringList args = app.arguments();
    for (int i = 1; i < args.size() - 1; ++i) {
        if (args[i] == QLatin1String("--socket"))
            socketPath = args[++i];
        else if (args[i] == QLatin1String("--nonce"))
            nonce = args[++i];
    }
    if (socketPath.isEmpty() || nonce.isEmpty()) {
        std::fprintf(stderr, "usage: kook-helper --socket <path> --nonce <token>\n");
        return 2;
    }

    HelperServer server(socketPath, nonce);
    QString error;
    if (!server.listen(&error)) {
        std::fprintf(stderr, "kook-helper: %s\n", qPrintable(error));
        return 1;
    }
    QObject::connect(&server, &HelperServer::finished, &app, &QCoreApplication::quit);
    return app.exec();
}
