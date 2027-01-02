#pragma once
#include <QString>
#include "domain/DvdCaseSize.h"

namespace darkeye::dvd_scene {
struct DvdItemViewModel {
    QString stableId;
    QString coverPath;
    QString title;
    int displayOrder = 0;
    bool selected = false;
    bool hasLocalVideo = false;
    QString alternateCoverPath;
    CaseSize caseSize=CaseSize::Single;
};
} // namespace darkeye::dvd_scene
