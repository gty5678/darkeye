#include "domain/Person.h"

namespace darkeye
{

QString PersonName::displayName(const QString &locale) const
{
    const QString *localized = &chinese;
    if (locale == QStringLiteral("zh_TW"))
        localized = &traditionalChinese;
    else if (locale == QStringLiteral("ja"))
        localized = &japanese;
    else if (locale == QStringLiteral("ko"))
        localized = &korean;

    const QString headline = localized->trimmed();
    if (!headline.isEmpty())
        return headline;

    // Korean interfaces prefer the original Japanese name when Korean is unavailable.
    const QString original = japanese.trimmed();
    if (locale == QStringLiteral("ko") && !original.isEmpty())
        return original;

    for (const QString &name : {chinese, original, traditionalChinese, korean, english, kana}) {
        const QString fallback = name.trimmed();
        if (!fallback.isEmpty())
            return fallback;
    }
    return {};
}

} // namespace darkeye
