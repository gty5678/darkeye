#pragma once

#include <QCoreApplication>
#include <QColor>
#include <QImage>
#include <QLabel>
#include <QString>
#include <atomic>
#include <memory>

namespace darkeye {

enum class ImageFitMode
{
    Contain,
    Cover,
    RightCover,
};

class AsyncImageLabel final : public QLabel
{
    Q_OBJECT
    Q_PROPERTY(QColor dropOutline MEMBER m_dropOutline)
    Q_PROPERTY(QColor activeDropOutline MEMBER m_activeDropOutline)
    Q_PROPERTY(QColor modifiedDropOutline MEMBER m_modifiedDropOutline)

public:
    explicit AsyncImageLabel(QWidget *parent = nullptr);

    ~AsyncImageLabel() override;

    QString source() const;
    void setSource(const QString &path);
    void clearSource();
    void reload();

    ImageFitMode fitMode() const;
    void setFitMode(ImageFitMode mode);
    QString placeholderText() const;
    void setPlaceholderText(const QString &text);
    void setDeferredLoading(bool deferred);
    void startDeferredLoad(int priority = 0);

signals:
    void imageLoaded(const QString &path);
    void imageLoadFailed(const QString &path);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void startLoad();
    void applyResult(quint64 requestId, const QString &path, const QImage &image, const QString &cacheKey);

    QColor m_dropOutline;
    QColor m_activeDropOutline;
    QColor m_modifiedDropOutline;
    QString m_source;
    QString m_placeholder = QCoreApplication::translate("Darkeye", "无图片");
    ImageFitMode m_fitMode = ImageFitMode::Contain;
    bool m_deferredLoading = false;
    bool m_loadPending = false;
    int m_loadPriority = 0;
    quint64 m_requestId = 0;
    std::shared_ptr<std::atomic_bool> m_cancelLoad;
};

} // namespace darkeye
