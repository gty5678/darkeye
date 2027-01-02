#pragma once
#include <QImage>
#include "dvd_scene/DvdItemViewModel.h"

namespace darkeye::dvd_scene {
struct SpineTexture {
    QImage image;
    int width=0;
    int sourceHeight=0;
    bool forceSingle=false;
    int left() const {
        const auto size=forceSingle ? CaseSize::Single : caseSizeFor(width,sourceHeight ? sourceHeight : image.height());
        const int margin=size==CaseSize::Triple ? 41 : size==CaseSize::Double ? 44 : 46;
        return width*margin/100;
    }
    int right() const { return width-left(); }
    int packed() const { return right()-left()+32; }
    bool valid() const { return width>0 && width<=32768 && left()>=16 && width-right()>=16 && packed()<width; }
    void pack();
    static QString pathFor(const QString &directory,const QString &key);
    bool load(const QString &directory,const QString &key,int height);
    void save(const QString &directory,const QString &key,qint64 budget) const;
    static void trim(const QString &directory,qint64 budget);
};
}
