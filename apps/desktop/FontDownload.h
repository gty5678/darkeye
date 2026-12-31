#pragma once

#include <QString>

class QWidget;

namespace darkeye {

QString plexFontDirectory(const QString &dataDirectory);

bool loadPlexFonts(const QString &directory);
bool installPlexFonts(const QByteArray &archive, const QString &directory);
bool downloadPlexFonts(const QString &directory, QWidget *parent);

} // namespace darkeye
