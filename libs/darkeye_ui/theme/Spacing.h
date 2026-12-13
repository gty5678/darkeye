#pragma once

#include <QMargins>

namespace darkeye::Spacing {
// Logical pixels. Page roots are flush. Inner panels retain their own padding.
inline constexpr int None = 0;
inline constexpr int XS = 2;
inline constexpr int S = 4;
inline constexpr int M = 6;
inline constexpr int L = 8;
inline constexpr int XL = 12;

inline constexpr int ToolbarGap = XS;
inline constexpr int ControlGap = S;
inline constexpr int ColumnGap = M;
inline constexpr int GroupGap = L;
inline constexpr int SectionGap = XL;
inline constexpr int PageMargin = None;
inline constexpr int PanelMargin = S;
inline constexpr int DialogMargin = L;
inline constexpr int CoverColumnGap = S;
inline constexpr int CoverRowGap = M;

constexpr QMargins inset(int size) { return {size, size, size, size}; }
inline constexpr auto Page = inset(PageMargin);
inline constexpr auto Panel = inset(PanelMargin);
inline constexpr auto ControlPadding = inset(S);
inline constexpr auto Dialog = inset(DialogMargin);
} // namespace darkeye::Spacing
