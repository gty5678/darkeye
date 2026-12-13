# DarkEye 极致紧凑间距

所有数值均为 Qt 逻辑像素。C++ 使用 [Spacing.h](theme/Spacing.h) 的语义常量，主题样式使用 [theme.qss](../../resources/styles/theme.qss) 中对应的 `space_N`。Qt 布局的默认间距由 [ThemeService.cpp](theme/ThemeService.cpp) 提供。

| 场景 | 间距 | C++ |
| --- | ---: | --- |
| Tab 内容和页面最外层四周 | 0 | `None` |
| 工具栏图标、标签、缩略图、封面与文字 | 2 | `ToolbarGap`、`XS` |
| 普通控件、表单行、标题与内容 | 4 | `ControlGap` |
| 表单列 | 6 | `ColumnGap` |
| 同级功能组 | 8 | `GroupGap` |
| 独立大区块 | 12 | `SectionGap` |
| 封面网格 | 横 4、纵 6 | `CoverColumnGap`、`CoverRowGap` |

Tab 内容和页面最外层使用 `Spacing::Page`（0），含滚动页面的内容根布局。内部面板使用 `Spacing::Panel`（4），独立对话框使用 `Spacing::Dialog`（8）。仅用于排版的子布局不重复添加边距。控件间隔和控件内边距独立设置。

普通按钮上下 2、左右 8，标签和表格单元格上下 2、左右 4。单行输入框上下 2，内容高 20，加上边框后总高 26。输入框左侧按 Qt 自带的文本缩进补偿，使不同控件的文字起点对齐。带勾选标记的列表保留原生横向缩进。

箭头、图标、切角、阴影、滚动条和拖动热区按实际几何尺寸预留。自绘内容的宽高计算与布局共用间距常量。修改密度时检查窄窗口、长文本、滚动范围和明暗主题。
