#pragma once

#include "TagMergeController.h"

namespace darkeye::cli {
MergeResult setTagType(QSqlDatabase db, const QString &id, const QString &type);
MergeResult classify(QSqlDatabase db, const settings::Paths &paths, const QString &path, bool dryRun);
}
