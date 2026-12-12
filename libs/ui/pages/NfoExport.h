#pragma once

#include "domain/Work.h"
#include "settings/Paths.h"
#include <QSqlDatabase>

class QWidget;
namespace darkeye::nfo
{
enum class ExportFormat { Kodi, MediaServer, Jvedio, Mdcz };

bool exportWork(const WorkDetails &details, ExportFormat format, const settings::Paths &paths,
                const QString &destination, const QString &locale, QString *error);
void chooseWorksToExport(QWidget *parent, QSqlDatabase database, const settings::Paths &paths);
}
