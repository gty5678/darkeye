#include "domain/Person.h"

namespace darkeye
{

QString PersonName::displayName(const QString &locale) const
{
    if (locale == QStringLiteral("zh_TW") && !traditionalChinese.trimmed().isEmpty())
        return traditionalChinese.trimmed();
    if (locale == QStringLiteral("ko") && !korean.trimmed().isEmpty())
        return korean.trimmed();
    if ((locale == QStringLiteral("ja") || locale == QStringLiteral("ko"))
        && !japanese.trimmed().isEmpty())
        return japanese.trimmed();

    for (const QString &name : {chinese, japanese, traditionalChinese, korean, english, kana})
        if (!name.trimmed().isEmpty())
            return name.trimmed();
    return {};
}

} // namespace darkeye
