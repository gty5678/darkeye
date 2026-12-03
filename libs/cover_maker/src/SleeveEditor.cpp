#include "cover_maker/SleeveEditor.h"
#include "cover_maker/CoverEditor.h"
#include <QCoreApplication>
#include <QFileDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QCheckBox>
#include <QSpinBox>
#include <QVBoxLayout>

namespace darkeye::cover_maker {
SleeveEditor::SleeveEditor(QWidget *parent, bool saveToWork) : QWidget(parent)
{
    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);
    auto *tools = new QVBoxLayout;
    auto *footer = new QVBoxLayout;
    m_editor = new CoverEditor(this, true, tools, footer);
    m_editor->setObjectName(QStringLiteral("sleeveComposition"));
    root->addWidget(m_editor, 1);
    connect(m_editor, &CoverEditor::compositionChanged, this, [this] { if (!m_loading) refresh(); });
    auto *exportButton = new QPushButton(QStringLiteral("导出 PNG…"), this);
    exportButton->setObjectName(QStringLiteral("sleeveExport"));
    exportButton->setVisible(!saveToWork);
    auto *apply = new QPushButton(saveToWork
        ? QCoreApplication::translate("Darkeye", "保存封面")
        : QStringLiteral("应用"), this);
    m_apply=apply;
    apply->setObjectName(QStringLiteral("sleeveApply"));
    apply->setProperty("variant", QStringLiteral("primary"));
    auto *guides = new QCheckBox(QStringLiteral("显示参考线与区域名"));
    guides->setObjectName(QStringLiteral("showSleeveGuides"));
    guides->setChecked(true);
    connect(guides, &QCheckBox::toggled, m_editor, &CoverEditor::setGuidesVisible);
    tools->addWidget(guides);
    auto *background = new QPushButton(QStringLiteral("画布底色…"));
    background->setObjectName(QStringLiteral("sleeveBackground"));
    auto *canvasActions = new QHBoxLayout;
    canvasActions->addWidget(background);
    tools->addLayout(canvasActions);
    connect(background,&QPushButton::clicked,m_editor,&CoverEditor::chooseBackgroundColor);
    auto *settings = new QPushButton(QStringLiteral("画布设置…"));
    settings->setObjectName(QStringLiteral("sleeveSettings"));
    canvasActions->addWidget(settings);
    connect(settings, &QPushButton::clicked, this, [this] {
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("sleeveSettingsDialog"));
        dialog.setProperty("coverEditor", true);
        dialog.setWindowTitle(QStringLiteral("画布设置"));
        auto *layout = new QVBoxLayout(&dialog);
        layout->setContentsMargins(16, 16, 16, 16);
        layout->setSpacing(12);
        auto *form = new QFormLayout; layout->addLayout(form);
        const auto current = document();
        const int values[] = {current.backWidth,current.spineWidth,current.frontWidth,current.height};
        const QStringList names{QStringLiteral("封底宽度"),QStringLiteral("书脊宽度"),QStringLiteral("封面宽度"),QStringLiteral("共同高度")};
        std::array<QSpinBox *,4> dimensions{};
        for(int i=0;i<4;++i) {
            auto *spin = new QSpinBox; spin->setRange(1,8192); spin->setSuffix(QStringLiteral(" px"));
            spin->setKeyboardTracking(false);spin->setValue(values[i]);
            spin->setObjectName(QStringLiteral("sleeveDimension%1").arg(i));dimensions[i]=spin;
            form->addRow(names[i],spin);
        }
        auto *summary = new QLabel; summary->setWordWrap(true); layout->addWidget(summary);
        auto *restore = new QPushButton(QStringLiteral("恢复默认尺寸"));
        restore->setObjectName(QStringLiteral("restoreSleeveDimensions"));layout->addWidget(restore);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setProperty("variant", QStringLiteral("primary"));
        layout->addWidget(buttons);
        const auto update = [dimensions,summary,buttons] {
            const int width = dimensions[0]->value()+dimensions[1]->value()+dimensions[2]->value();
            const bool valid = width<=8192;
            buttons->button(QDialogButtonBox::Ok)->setEnabled(valid);
            summary->setText(valid
                ? QStringLiteral("完整封套：%1 × %2 px\n宽度比例：%3 : %4 : %5").arg(width).arg(dimensions[3]->value())
                    .arg(dimensions[0]->value()).arg(dimensions[1]->value()).arg(dimensions[2]->value())
                : QStringLiteral("总宽不能超过 8192 px，请减小分区宽度。"));
        };
        for(auto *spin:dimensions)connect(spin,&QSpinBox::valueChanged,&dialog,[update](int){update();});
        connect(restore,&QPushButton::clicked,&dialog,[dimensions]{
            const SleeveDocument preset; const int defaults[]={preset.backWidth,preset.spineWidth,preset.frontWidth,preset.height};
            for(int i=0;i<4;++i)dimensions[i]->setValue(defaults[i]);
        });
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        update();dialog.resize(380,300);
        if(dialog.exec()!=QDialog::Accepted)return;
        auto d = document();d.backWidth=dimensions[0]->value();d.spineWidth=dimensions[1]->value();
        d.frontWidth=dimensions[2]->value();d.height=dimensions[3]->value();
        resizeCoverCanvas(d.composition, d.outputSize());
        setDocument(d,false);
    });
    footer->addWidget(exportButton);
    footer->addWidget(apply);
    connect(exportButton, &QPushButton::clicked, this, [this] {
        auto path = QFileDialog::getSaveFileName(this, QStringLiteral("导出完整封套"), QStringLiteral("sleeve.png"), QStringLiteral("PNG (*.png)"));
        if (path.isEmpty()) return;
        if (!path.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)) path += QStringLiteral(".png");
        QString error;
        if (!saveSleeve(document(), path, &error)) QMessageBox::warning(this, QStringLiteral("导出失败"), error);
    });
    connect(apply, &QPushButton::clicked, this, [this] {
        const auto image = renderSleeve(document());
        if (image.isNull()) QMessageBox::warning(this, QStringLiteral("合成失败"), QStringLiteral("请检查尺寸或可用内存。"));
        else emit applyRequested(image);
    });
    m_document.unified = true;
    m_document.composition.editableImageLayers = true;
    m_document.composition.editableTextLayers = true;
    m_document.composition.showImagePlaceholders = false;
    setDocument(m_document);
}
void SleeveEditor::addImage(const QString &path)
{
    m_editor->addImages({path});
}

void SleeveEditor::addAssetStrip(QWidget *strip)
{
    static_cast<QHBoxLayout *>(layout())->insertWidget(0, strip);
}

void SleeveEditor::setApplyVisible(bool visible) {m_apply->setVisible(visible);}
SleeveDocument SleeveEditor::document() const
{
    auto d = m_document;
    d.unified = true;
    if (m_editor) {
        d.composition = m_editor->document();const auto widths=d.composition.sleeveWidths;
        if(widths[0]>0 && widths[1]>0 && widths[2]>0 && widths[0]+widths[1]+widths[2]==d.composition.outputSize.width()) {
            d.backWidth=widths[0];d.spineWidth=widths[1];d.frontWidth=widths[2];d.height=d.composition.outputSize.height();
        }
    }
    return d;
}
void SleeveEditor::setDocument(const SleeveDocument &d, bool resetHistory)
{
    if (!validSleeve(d)) return;
    const auto composition = unifiedComposition(d);
    m_loading = true; m_document = d;
    m_document.unified = true;
    m_document.composition = composition;
    m_document.composition.sleeveWidths={d.backWidth,d.spineWidth,d.frontWidth};
    m_editor->setDocument(m_document.composition,resetHistory);
    m_loading = false; refresh();
}
void SleeveEditor::refresh()
{
    const auto d = document();
    m_editor->setGuideLines({qreal(d.backWidth)/d.outputSize().width(),
        qreal(d.backWidth+d.spineWidth)/d.outputSize().width()});
}
}
