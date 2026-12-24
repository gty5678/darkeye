#pragma once
#include <QImage>

namespace darkeye::dvd_scene {
struct SpineTexture {
    QImage image;
    int width=0;
    int left() const { return width*46/100; }
    int right() const { return (width*54+99)/100; }
    int packed() const { return right()-left()+32; }
    bool valid() const { return width>0 && width<=32768 && left()>=16 && width-right()>=16 && packed()<width; }
    void pack();
    static QString pathFor(const QString &directory,const QString &key);
    bool load(const QString &directory,const QString &key,int height);
    void save(const QString &directory,const QString &key,qint64 budget) const;
    static void trim(const QString &directory,qint64 budget);
};
}
