#include "SpineTexture.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QSaveFile>
#include <QMutex>
#include <QRegularExpression>
#include <QThread>
#include <cstring>

namespace darkeye::dvd_scene {
void SpineTexture::pack()
{
    width=image.width();
    // Keep opaque JPEG output in its native format while shrinking the side
    // panels. Only the small packed texture needs conversion for upload.
    if(!valid() || image.format()!=QImage::Format_RGB32)
        image=image.convertToFormat(QImage::Format_RGBA8888);
    if(!valid() || image.isNull()) return;
    const int h=image.height();
    auto side=[&](int start,int count) {
        // Both working formats use four bytes per pixel. Keep the source alive until scaled()
        // finishes so the two large side panels never need temporary copies.
        const QImage panel(image.constBits()+4*start,count,h,image.bytesPerLine(),image.format());
        return panel.scaled(16,h,Qt::IgnoreAspectRatio,Qt::SmoothTransformation)
            .convertToFormat(image.format());
    };
    const auto a=side(0,left()), b=side(right(),width-right());
    QImage result(packed(),h,image.format());
    if(a.isNull() || b.isNull() || result.isNull()) {
        width=0;
        image=image.convertToFormat(QImage::Format_RGBA8888);
        return;
    }
    for(int y=0;y<h;++y) {
        auto *row=result.scanLine(y);
        std::memcpy(row,a.constScanLine(y),64);
        std::memcpy(row+64,image.constScanLine(y)+4*left(),4*(right()-left()));
        std::memcpy(row+result.bytesPerLine()-64,b.constScanLine(y),64);
    }
    image=std::move(result).convertToFormat(QImage::Format_RGBA8888);
}

QString SpineTexture::pathFor(const QString &directory,const QString &key)
{
    return QDir(directory).filePath("dvd3d-v1-"+key+".rgba");
}

static QByteArray digest(const QImage &image)
{
    return QCryptographicHash::hash(QByteArrayView(image.constBits(),image.sizeInBytes()),QCryptographicHash::Sha256);
}

bool SpineTexture::load(const QString &directory,const QString &key,int height)
{
    QFile file(pathFor(directory,key));
    if(!file.open(QIODevice::ReadWrite|QIODevice::ExistingOnly) && !file.open(QIODevice::ReadOnly)) return false;
    QDataStream stream(&file);
    qint32 version=0,w=0,h=0,x0=0,x1=0,p=0;
    stream>>version>>w>>h>>x0>>x1>>p;
    const auto signature=file.read(64), checksum=file.read(32);
    SpineTexture entry{{},w,h,forceSingle};
    if(version!=1 || signature!=key.toLatin1() || !entry.valid() || h<=0 || h>qMin(height,32768)
       || x0!=entry.left() || x1!=entry.right() || p!=entry.packed()
       || file.bytesAvailable()!=4LL*p*h || file.bytesAvailable()>256LL*1024*1024) return false;
    QImage data(p,h,QImage::Format_RGBA8888);
    if(data.isNull() || file.read(reinterpret_cast<char *>(data.bits()),data.sizeInBytes())!=data.sizeInBytes()
       || digest(data)!=checksum) return false;
    if(file.isWritable()) file.setFileTime(QDateTime::currentDateTimeUtc(),QFileDevice::FileModificationTime);
    image=std::move(data);
    width=w;
    return true;
}

void SpineTexture::save(const QString &directory,const QString &key,qint64 budget) const
{
    if(!valid() || image.sizeInBytes()+120>budget || image.sizeInBytes()>256LL*1024*1024
       || !QDir().mkpath(directory)) return;
    QSaveFile file(pathFor(directory,key));
    if(!file.open(QIODevice::WriteOnly)) return;
    QDataStream stream(&file);
    stream<<qint32(1)<<qint32(width)<<qint32(image.height())<<qint32(left())<<qint32(right())<<qint32(packed());
    if(stream.status()!=QDataStream::Ok || file.write(key.toLatin1())!=64 || file.write(digest(image))!=32
       || file.write(reinterpret_cast<const char *>(image.constBits()),image.sizeInBytes())!=image.sizeInBytes()
       || !file.commit()) return;
}

void SpineTexture::trim(const QString &directory,qint64 budget)
{
    // A single cold load can exceed the budget by more than one batch.
    // Keep walking this snapshot even if no further requests arrive.
    if(directory.isEmpty() || budget<=0) return;
    static QMutex mutex;
    QMutexLocker lock(&mutex);
    auto files=QDir(directory).entryInfoList({"dvd3d-v1-*.rgba"},QDir::Files|QDir::NoSymLinks,QDir::Time);
    const QRegularExpression cacheName(QStringLiteral("^dvd3d-v1-[0-9a-f]{64}\\.rgba$"));
    files.removeIf([&](const QFileInfo &file) { return !cacheName.match(file.fileName()).hasMatch(); });
    qint64 used=0;
    int removed=0;
    for(const auto &file:files) used+=file.size();
    for(auto it=files.crbegin();it!=files.crend() && used>budget;++it) {
        // A concurrent hit or atomic rebuild may have refreshed this entry.
        if(QFileInfo(it->absoluteFilePath()).lastModified()!=it->lastModified()) continue;
        if(QFile::remove(it->absoluteFilePath())) used-=it->size();
        if(++removed%32==0) QThread::yieldCurrentThread();
    }
}
}
