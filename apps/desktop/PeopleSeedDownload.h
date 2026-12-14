#pragma once

class QSqlDatabase;
class QWidget;

namespace darkeye {
namespace settings { class Paths; }

bool downloadInitialPeople(const QSqlDatabase &database, const settings::Paths &paths,
                           QWidget *parent = nullptr);

} // namespace darkeye
