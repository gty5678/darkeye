#pragma once

#include <QString>

namespace darkeye::fanart
{

QString filePrefix(const QString &serial);
QString storeImage(const QString &directory, const QString &serial, qsizetype position,
                   const QString &source, QString *error, bool alreadyJpeg = false);

} // namespace darkeye::fanart
