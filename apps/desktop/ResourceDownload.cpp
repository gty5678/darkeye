#include "ResourceDownload.h"

#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProgressDialog>
#include <QTimer>

namespace darkeye {

std::optional<QByteArray> downloadResource(QNetworkAccessManager &network, const QUrl &url,
                                          qint64 limit, const QString &title, const QString &label,
                                          QWidget *parent, QString &error)
{
    QProgressDialog progress(label, QCoreApplication::translate("Darkeye", "取消"), 0, 0, parent);
    progress.setWindowTitle(title);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    QObject::connect(&progress, &QProgressDialog::canceled, &progress, &QDialog::reject);

    QByteArray bytes;
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    auto *reply = network.get(request);
    reply->setReadBufferSize(64 * 1024);
    QObject::connect(reply, &QNetworkReply::readyRead, &progress, [&] {
        if (reply->bytesAvailable() > limit - bytes.size()) {
            error = QCoreApplication::translate("Darkeye", "下载文件超出大小限制。");
            reply->abort();
            return;
        }
        bytes.append(reply->readAll());
    });
    QObject::connect(reply, &QNetworkReply::downloadProgress, &progress, [&](qint64 received, qint64 total) {
        if (total > 0 && total <= limit) {
            progress.setRange(0, static_cast<int>(total));
            progress.setValue(static_cast<int>(received));
        }
    });
    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, reply, &QNetworkReply::abort);
    QObject::connect(reply, &QNetworkReply::finished, &progress, &QDialog::accept,
                     Qt::QueuedConnection);
    deadline.start(120000);
    const bool completed = progress.exec() == QDialog::Accepted && reply->isFinished();
    reply->disconnect(&progress);
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (!completed) {
        error.clear();
        reply->abort();
    } else if (status != 200 && (status != 0 || reply->error() == QNetworkReply::NoError)) {
        // An oversized HTTP error page is not an oversized resource.
        error = QCoreApplication::translate("Darkeye", "资料服务器返回了意外响应（HTTP %1）。")
                    .arg(status);
    } else if (reply->error() != QNetworkReply::NoError && error.isEmpty()) {
        error = reply->errorString();
    }
    delete reply;
    if (!completed || !error.isEmpty())
        return std::nullopt;
    return bytes;
}

} // namespace darkeye
