#pragma once
#include "CoverDocument.h"

namespace darkeye::cover_maker {
// Left to right: back, spine, front. Pixel dimensions specify exact proportions.
struct SleeveDocument {
    // The default 2184 px width is split evenly on either side of the 114 px spine.
    int backWidth = 1035;
    int spineWidth = 114;
    int frontWidth = 1035;
    int height = 1468;
    std::array<CoverDocument, 3> panels; // Legacy partitioned documents.
    bool unified = false;
    CoverDocument composition{.backgroundColor = Qt::white};
    QSize outputSize() const { return {backWidth + spineWidth + frontWidth, height}; }
};
CoverDocument unifiedComposition(const SleeveDocument &document);
bool validSleeve(const SleeveDocument &document);
QRectF panelRect(const SleeveDocument &document, int index);
void paintSleeve(QPainter &painter, const QRectF &target, const SleeveDocument &document);
QImage renderSleeve(const SleeveDocument &document);
bool saveSleeve(const SleeveDocument &document, const QString &path, QString *error = nullptr);
}
