#include "darkeye_ui/components/OctImage.h"
#include "darkeye_ui/UiResources.h"
#include "darkeye_ui/components/SoftShadow.h"
#include "darkeye_ui/theme/ChamferPath.h"

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QImageReader>
#include <QFileInfo>
#include <QPainter>
#include <QMetaObject>
#include <QPointer>
#include <QScopeGuard>
#include <QThreadPool>

namespace darkeye {

namespace {

constexpr auto kAnonymousImagePath = ":/icons/anonymous.jpg";

qreal avatarShadowMargin(int diameter, bool shadow)
{
    return shadow ? qMin(8.0, diameter / 8.0) : 0.0;
}

QImage readAvatar(const QString &path, const QSize &targetSize, qreal dpr)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize pixels(qCeil(targetSize.width() * dpr), qCeil(targetSize.height() * dpr));
    if (reader.size().isValid())
        reader.setScaledSize(reader.size().scaled(pixels, Qt::KeepAspectRatioByExpanding));
    const QImage image = reader.read();
    // Some image handlers cannot downsample while decoding.
    return image.isNull() ? image
                          : image.scaled(pixels, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
}

QImage renderAvatar(const QImage &source, const QSize &size, const QPainterPath &path,
                    bool shadow, qreal dpr)
{
    const QSize pixels(qCeil(size.width() * dpr), qCeil(size.height() * dpr));
    QImage composite;
    if (shadow) {
        composite = renderSoftShadow(pixels, path, dpr, 2.0, 2.0);
    } else {
        composite = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
        composite.setDevicePixelRatio(dpr);
        composite.fill(Qt::transparent);
    }
    QImage face(pixels, QImage::Format_ARGB32_Premultiplied);
    face.setDevicePixelRatio(dpr);
    face.fill(Qt::transparent);
    {
        QPainter painter(&face);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillPath(path, Qt::white);
        // SourceIn preserves the antialiased alpha of the polygon boundary.
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const qreal side = qMin(source.width(), source.height());
        painter.drawImage(path.boundingRect(), source,
                           QRectF((source.width() - side) / 2,
                                  (source.height() - side) / 2, side, side));
    }
    QPainter painter(&composite);
    painter.drawImage(QPointF(0, 0), face);
    painter.end();
    return composite;
}

} // namespace

OctImage::OctImage(const QString &imagePath, const QString &basePath, int diameter,
                   bool shadow, QWidget *parent, bool deferImage, Qt::AlignmentFlag verticalAlignment)
    : QLabel(parent), m_diameter(qMax(16, diameter)), m_basePath(basePath), m_shadow(shadow),
      m_imageActive(!deferImage), m_verticalAlignment(verticalAlignment)
{
    setProperty("avatarShadow", m_shadow);
    setProperty("avatarDiameter", m_diameter);
    setObjectName(QStringLiteral("DesignOctImage"));
    // Top alignment removes the upper inset. Shorten the widget by the same
    // amount to keep the lower inset reserved for the shadow.
    const qreal topInset = verticalAlignment == Qt::AlignTop
        ? avatarShadowMargin(m_diameter, m_shadow) : 0.0;
    setFixedSize(m_diameter, qCeil(m_diameter - topInset));
    setAlignment(Qt::AlignCenter);
    setCursor(Qt::ArrowCursor);
    setMouseTracking(true);
    setAttribute(Qt::WA_TranslucentBackground);
    updateImage(imagePath);
}

QString OctImage::source() const { return m_source; }

void OctImage::setImageActive(bool active)
{
    if (m_imageActive == active) return;
    m_imageActive = active;
    ++m_request;
    if (active) {
        startLoad();
    } else {
        clear();
        m_renderCache = {};
        update();
    }
}

void OctImage::updateImage(const QString &imagePath, bool keepCurrentImage)
{
    initializeUiResources();
    const QString previousSource = m_source;
    m_source = resolvedPath(imagePath);
    if (m_source.isEmpty() || !QFileInfo::exists(m_source)) {
        m_source = QString::fromLatin1(kAnonymousImagePath);
    }
    if (keepCurrentImage && m_source == previousSource && m_source == QLatin1String(kAnonymousImagePath))
        return;
    ++m_request;
    if (!keepCurrentImage) {
        clear();
        m_renderCache = {};
    }
    startLoad();
}

QString OctImage::resolvedPath(const QString &imagePath) const
{
    if (imagePath.trimmed().isEmpty()) return {};
    if (QFileInfo(imagePath).isAbsolute() || m_basePath.isEmpty()) return imagePath;
    return QDir(m_basePath).filePath(imagePath);
}

void OctImage::startLoad()
{
    if (!m_imageActive || m_loading) return;
    m_loading = true;
    const quint64 request = m_request;
    const QString path = m_source;
    const qreal dpr = devicePixelRatioF();
    const QSize targetSize = size();
    const auto shape = avatarPath();
    const bool shadow = m_shadow;
    QPointer<OctImage> guard(this);
    QThreadPool::globalInstance()->start([guard, request, path, dpr, targetSize, shape, shadow] {
        const QImage image = readAvatar(path, targetSize, dpr);
        const QImage rendered = image.isNull() ? QImage()
            : renderAvatar(image, targetSize, shape, shadow, dpr);
        if (guard.isNull()) return;
        QMetaObject::invokeMethod(guard, [guard, request, path, image, rendered] {
            if (!guard.isNull()) guard->applyImage(request, path, image, rendered);
        }, Qt::QueuedConnection);
    });
}

void OctImage::applyImage(quint64 request, const QString &path, const QImage &image,
                          const QImage &rendered)
{
    m_loading = false;
    if (request != m_request || path != m_source) {
        startLoad();
        return;
    }
    if (image.isNull()) {
        m_renderCache = {};
        setText(QCoreApplication::translate("Darkeye", "无图片"));
        return;
    }
    setPixmap(QPixmap::fromImage(image));
    m_renderCache = QPixmap::fromImage(rendered);
    update();
    emit imageReady(image);
    emit imageLoaded(path);
}

bool OctImage::event(QEvent *event)
{
    if (event->type() == QEvent::Enter) {
        const auto *enterEvent = static_cast<QEnterEvent *>(event);
        setCursor(containsAvatarPoint(enterEvent->position())
                      ? Qt::PointingHandCursor : Qt::ArrowCursor);
    } else if (event->type() == QEvent::MouseMove) {
        const auto *mouseEvent = static_cast<QMouseEvent *>(event);
        setCursor(containsAvatarPoint(mouseEvent->position())
                      ? Qt::PointingHandCursor : Qt::ArrowCursor);
    } else if (event->type() == QEvent::Leave) {
        setCursor(Qt::ArrowCursor);
    }
    const bool handled = QLabel::event(event);
    if (event->type() == QEvent::DevicePixelRatioChange && !m_source.isEmpty()) {
        ++m_request;
        // Retain the previous bitmap until the replacement has been prepared.
        startLoad();
    }
    return handled;
}

QPainterPath OctImage::avatarPath() const
{
    const qreal margin = avatarShadowMargin(m_diameter, m_shadow);
    QRectF bounds = QRectF(0, 0, m_diameter, m_diameter)
                        .adjusted(margin, margin, -margin, -margin);
    if (m_verticalAlignment == Qt::AlignTop)
        bounds.moveTop(0);
    return chamferPath(bounds, regularOctagonCut(bounds.width()));
}

bool OctImage::containsAvatarPoint(const QPointF &point) const
{
    return avatarPath().contains(point);
}

QPixmap OctImage::grabWithAvatars(QWidget &widget, const QRect &rect)
{
    // The list releases offscreen avatars. Decode those during the grab without
    // changing which cards or avatars the scrolling page keeps active.
    const auto avatars = widget.findChildren<OctImage *>();
    for (auto *avatar : avatars) avatar->m_capturing = true;
    const auto restore = qScopeGuard([&] {
        for (auto *avatar : avatars) avatar->m_capturing = false;
    });
    return widget.grab(rect);
}

void OctImage::paintEvent(QPaintEvent *event)
{
    if (m_capturing && m_renderCache.isNull()) {
        const qreal dpr = devicePixelRatioF();
        const QImage image = readAvatar(m_source, size(), dpr);
        if (!image.isNull()) {
            QPainter painter(this);
            painter.drawImage(QPoint(0, 0), renderAvatar(image, size(), avatarPath(), m_shadow, dpr));
            return;
        }
    }
    if (m_renderCache.isNull()) {
        QLabel::paintEvent(event);
        return;
    }
    QPainter painter(this);
    painter.drawPixmap(0, 0, m_renderCache);
}

} // namespace darkeye
