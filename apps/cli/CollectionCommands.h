#pragma once

#include "TagMergeController.h"
#include <QCommandLineParser>

namespace darkeye::cli {
MergeResult collectionCommand(QSqlDatabase db, const QCommandLineParser &parser, const QStringList &args);
}
