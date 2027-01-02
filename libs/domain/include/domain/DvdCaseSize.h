#pragma once
#include <QStringView>

namespace darkeye::dvd_scene {
enum class CaseSize { Single, Double, Triple };

// FC2 artwork does not encode the thickness of a physical sleeve.
inline bool isFc2Cover(QStringView fileName)
{
    return fileName.startsWith(u"FC2",Qt::CaseInsensitive);
}

inline CaseSize caseSizeFor(int width,int height)
{
    if(height<=0) return CaseSize::Single;
    const double ratio=double(width)/height;
    if(ratio>=1.54 && ratio<1.63) return CaseSize::Double;
    if(ratio>=1.63 && ratio<1.71) return CaseSize::Triple;
    return CaseSize::Single;
}

inline int extraMillimeters(CaseSize size)
{
    return size==CaseSize::Triple ? 25 : size==CaseSize::Double ? 13 : 0;
}

inline double spineFraction(CaseSize size)
{
    return size==CaseSize::Triple ? 0.152 : size==CaseSize::Double ? 0.092 : 114.0/2184;
}
} // namespace darkeye::dvd_scene
