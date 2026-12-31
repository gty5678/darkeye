#pragma once

#include "TagMergeController.h"

namespace darkeye {
QString display(QString text);
MergeResult runMergeCommand(QSqlDatabase db, const settings::Paths &paths,
                            const QString &filePath, bool dryRun);
}
