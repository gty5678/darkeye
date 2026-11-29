#include "domain/Work.h"

namespace darkeye
{
namespace
{

QString workText(const QString &locale, const QString &chinese, const QString &japanese,
                 const QString &traditionalChinese, const QString &korean)
{
    if (locale == QStringLiteral("zh_TW") && !traditionalChinese.isEmpty())
        return traditionalChinese;
    if (locale == QStringLiteral("ko") && !korean.isEmpty())
        return korean;
    if ((locale == QStringLiteral("ja") || locale == QStringLiteral("ko")) && !japanese.isEmpty())
        return japanese;
    return chinese.isEmpty() ? japanese : chinese;
}

} // namespace

QString Work::titleForLocale(const QString &locale) const
{
    return workText(locale, chineseTitle, japaneseTitle, traditionalChineseTitle, koreanTitle);
}

QString Work::storyForLocale(const QString &locale) const
{
    return workText(locale, chineseStory, japaneseStory, traditionalChineseStory, koreanStory);
}

QString WorkSummary::titleForLocale(const QString &locale) const
{
    return workText(locale, chineseTitle, japaneseTitle, traditionalChineseTitle, koreanTitle);
}

} // namespace darkeye
