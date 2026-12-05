#pragma once

#include <QWidget>
#include <QJsonObject>

#include <functional>
#include <utility>

namespace darkeye
{

class PersonNavPage final : public QWidget
{
    Q_OBJECT

public:
    using NameProvider = std::function<std::pair<QString, QString>()>;
    explicit PersonNavPage(QString configFile, const QString &testIdPrefix,
                           NameProvider names, QWidget *parent = nullptr);

private:
    void openLink(const QJsonObject &config) const;

    QString m_configFile;
    NameProvider m_names;
};

} // namespace darkeye
