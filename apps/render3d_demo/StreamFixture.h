#pragma once
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QRandomGenerator>

inline int generateStreamFixture(const QString &path)
{
    if(path.isEmpty() || QFileInfo::exists(path) || !QDir().mkpath(path)) return 3;
    QRandomGenerator rng(8128);
    QJsonArray items;
    for(int i=0;i<1000;++i) {
        const QString id=QString::number(i).rightJustified(4,'0');
        const QString file=id+(i%2 ? ".jpg" : ".png");
        QImage image(2184,1468,QImage::Format_RGB32);
        image.fill(QColor::fromHsv(rng.bounded(360),180,175));
        QPainter painter(&image);
        painter.fillRect(1010,0,164,1468,QColor::fromHsv(i*137%360,200,135));
        painter.setPen(Qt::white);
        for(int x=1020;x<1170;x+=7) painter.drawLine(x,50,x,330);
        painter.setFont(QFont("Arial",84,QFont::Bold));
        for(int x:{500,1684}) painter.drawText(QRect(x-400,0,800,1468),Qt::AlignCenter,id);
        painter.translate(1092,734);
        painter.rotate(90);
        painter.drawText(QRect(-350,-80,700,160),Qt::AlignCenter,id);
        painter.end();
        if(!image.save(QDir(path).filePath(file))) return 4;
        items.append(QJsonObject{{"stableId",id},{"coverPath",file},{"displayOrder",i}});
    }
    QFile manifest(QDir(path).filePath("items.json"));
    auto bytes=QJsonDocument(QJsonObject{{"items",items}}).toJson();
    return manifest.open(QFile::NewOnly|QFile::WriteOnly) && manifest.write(bytes)==bytes.size() && manifest.flush()?0:5;
}
