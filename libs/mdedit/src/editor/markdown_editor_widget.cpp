#include <QCoreApplication>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVariantAnimation>
#include "markdown_editor_widget.h"
#include "highlighter.h"
#include "project_file_tree.h"
#include "../markdown/renderer.h"

namespace {
class OutlineToggle final : public QToolButton {
public:
    using QToolButton::QToolButton;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QToolButton::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(palette().color(QPalette::ButtonText), 2,
                            Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.translate(QRectF(rect()).center());
        constexpr qreal scale = 20.0 / 24.0;
        painter.scale(scale, scale);
        painter.translate(-12, -12);

        // Match Darkeye's sidebar glyph on a centered, square 24-unit grid.
        QPainterPath glyph;
        glyph.addRoundedRect(QRectF(3, 3, 18, 18), 2, 2);
        glyph.moveTo(15, 3);
        glyph.lineTo(15, 21);
        const qreal direction = isChecked() ? 1 : -1;
        glyph.moveTo(9 - 1.5 * direction, 9);
        glyph.lineTo(9 + 1.5 * direction, 12);
        glyph.lineTo(9 - 1.5 * direction, 15);
        painter.drawPath(glyph);
    }
};
}

class MarkdownEditorWidget::OutlineResizeHandle final : public QWidget {
public:
    using QWidget::QWidget;
    std::function<void(int)> resizeOutline;
    QColor background, line, hover, pressed;

protected:
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::UngrabMouse || event->type() == QEvent::EnabledChange)
            dragging = false;
        if (event->type() == QEvent::Enter || event->type() == QEvent::Leave ||
            event->type() == QEvent::UngrabMouse || event->type() == QEvent::EnabledChange)
            update();
        return QWidget::event(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), background.isValid() ? background : palette().color(QPalette::Base));
        QColor color = line.isValid() ? line : palette().color(QPalette::Mid);
        if (dragging)
            color = pressed.isValid() ? pressed : palette().color(QPalette::Highlight);
        else if (isEnabled() && underMouse())
            color = hover.isValid() ? hover : palette().color(QPalette::Highlight);
        painter.fillRect(rect().center().x(), 0, 1, height(), color);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        startX = event->globalPosition().x();
        startWidth = parentWidget()->width();
        dragging = true;
        update();
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!dragging) return;
        resizeOutline(startWidth + qRound(startX - event->globalPosition().x()));
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        dragging = false;
        update();
        event->accept();
    }

private:
    bool dragging = false;
    qreal startX = 0;
    int startWidth = 0;
};

MarkdownEditorWidget::MarkdownEditorWidget(QWidget *parent):QWidget(parent){
    auto *layout=new QHBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(0);layout->addWidget(pages,1);
    editor->viewport()->installEventFilter(this);
    preview->setAcceptDrops(true);
    preview->viewport()->installEventFilter(this);
    setFocusProxy(preview);
    timer.setSingleShot(true);timer.setInterval(150);
        previewAction=new QAction(QCoreApplication::translate("MdEdit", "Live 编辑"),this);previewAction->setCheckable(true);previewAction->setChecked(true);previewAction->setShortcut(QKeySequence("Ctrl+E"));
        previewAction->setToolTip(QString::fromUtf8(shortcutLabel)+QCoreApplication::translate("MdEdit", "E 切换 Live / 源码"));
        previewAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);addAction(previewAction);
        previewAction->setObjectName("livePreviewAction");editor->setObjectName("markdownEditor");preview->setObjectName("markdownPreview");
        editor->setFrameShape(QFrame::NoFrame);editor->setFont(QFont(editorFont,14));editor->setTabStopDistance(32);editor->document()->setDocumentMargin(32);highlighter=new Highlighter(editor->document());
        preview->setFrameShape(QFrame::NoFrame);preview->setFont(QFont(previewFont,13));preview->document()->setDocumentMargin(40);preview->setOpenLinks(false);
        pages->addWidget(editor);pages->addWidget(preview);pages->setCurrentIndex(1);
        preview->sourceChanged=[this](const QString &text){
            const QString before=markdown();int begin=0,oldEnd=before.size(),newEnd=text.size();
            while(begin<oldEnd&&begin<newEnd&&before[begin]==text[begin])++begin;
            while(oldEnd>begin&&newEnd>begin&&before[oldEnd-1]==text[newEnd-1]){--oldEnd;--newEnd;}
            if(begin==oldEnd&&begin==newEnd)return;
            QTextCursor c(editor->document());c.setPosition(begin);c.setPosition(oldEnd,QTextCursor::KeepAnchor);
            c.insertText(text.mid(begin,newEnd-begin));
        };
        preview->history=[this](bool redo){
            auto *doc=editor->document();
            if(redo?!doc->isRedoAvailable():!doc->isUndoAvailable())return;
            const int scroll=preview->verticalScrollBar()->value();
            const int horizontal=preview->horizontalScrollBar()->value();
            const bool updates=preview->updatesEnabled();
            preview->setUpdatesEnabled(false);
            // The document returns the history operation's caret. The hidden
            // source editor's cursor does not track live edits reliably.
            QTextCursor caret(doc);
            if(redo)doc->redo(&caret);else doc->undo(&caret);
            editor->setTextCursor(caret);
            timer.stop();render();
            preview->restoreSourceSelection(caret.anchor(),caret.position());
            preview->verticalScrollBar()->setValue(scroll);
            preview->horizontalScrollBar()->setValue(horizontal);
            preview->setUpdatesEnabled(updates);
        };
        connect(editor,&QPlainTextEdit::textChanged,this,[this]{timer.start();emit textChanged();});
        connect(editor->document(),&QTextDocument::modificationChanged,this,&MarkdownEditorWidget::modificationChanged);
        connect(&timer,&QTimer::timeout,this,[this]{if(isLiveMode())render();});
        connect(previewAction,&QAction::toggled,this,[this](bool enabled){
            const int caretY=enabled?editor->cursorRect().top():preview->cursorRect().top();
            const bool updates=pages->updatesEnabled();
            pages->setUpdatesEnabled(false);
            timer.stop();
            const auto sourceCaret=editor->textCursor();
            if(enabled){
                render();
            }else{
                const auto selection=preview->sourceSelection();
                QTextCursor caret(editor->document());caret.setPosition(selection.first);
                caret.setPosition(selection.second,QTextCursor::KeepAnchor);editor->setTextCursor(caret);
            }
            pages->setCurrentWidget(enabled?static_cast<QWidget *>(preview):editor);previewAction->setText(enabled?QCoreApplication::translate("MdEdit", "Live 编辑"):QCoreApplication::translate("MdEdit", "源码"));
            setFocusProxy(enabled?static_cast<QWidget *>(preview):editor);
            if(enabled){
                preview->setFocus();
                preview->restoreSourceSelection(sourceCaret.anchor(),sourceCaret.position());
            }else{editor->setFocus();editor->ensureCursorVisible();}
            // Plain text scrolls in visual lines; rich text scrolls in pixels.
            // Measure one scroll step so both views retain the caret's viewport
            // height even with wrapping, different fonts and block spacing.
            auto alignCaret=[caretY](auto *view){
                auto *bar=view->verticalScrollBar();
                for(int attempt=0;attempt<3;++attempt){
                    const int before=bar->value(),y=view->cursorRect().top();
                    const int step=before<bar->maximum()?1:-1;
                    bar->setValue(before+step);
                    const int moved=bar->value()-before;
                    const int pixels=y-view->cursorRect().top();
                    if(!moved||!pixels)break;
                    const int target=before+qRound(qreal(y-caretY)*moved/pixels);
                    bar->setValue(target);
                    if(bar->value()==before)break;
                }
            };
            if(enabled)alignCaret(preview);else alignCaret(editor);
            pages->setUpdatesEnabled(updates);
            emit liveModeChanged(enabled);
        });
        connect(preview,&QTextBrowser::anchorClicked,this,[this](const QUrl &url){
            if (isRelativeMarkdownLink(normalizedWebLink(url))) {
                const QFileInfo file(baseUrl.resolved(url).toLocalFile());
                const QString root = projectRoot.isEmpty() ? QString{} : QDir(projectRoot).canonicalPath();
                if (mdedit::pathIsWithin(file.canonicalFilePath(), root))
                    emit fileLinkActivated(file.absoluteFilePath());
            }else if(url.scheme()=="mdedit-wiki"){
                followWikiLink(QUrl::fromPercentEncoding(url.path(QUrl::FullyEncoded).mid(1).toUtf8()));
            }else if(url.isLocalFile()){
                const QFileInfo folder(url.toLocalFile());
                QString error;
                if(!url.isValid()||!url.authority().isEmpty()||folder.isRelative()||!folder.isDir())
                    error=QCoreApplication::translate("MdEdit", "请确认链接指向本机上存在的文件夹。");
                else if(!QDesktopServices::openUrl(QUrl::fromLocalFile(folder.absoluteFilePath())))
                    error=QCoreApplication::translate("MdEdit", "系统文件管理器无法打开此文件夹。");
                if(!error.isEmpty()){
                    auto *message=new QMessageBox(QMessageBox::Information,QCoreApplication::translate("MdEdit", "无法打开文件夹"),error,QMessageBox::Ok,this);
                    message->setAttribute(Qt::WA_DeleteOnClose);message->open();
                }
            }else if(const auto web=normalizedWebLink(url);web.scheme()=="https"||web.scheme()=="http")QDesktopServices::openUrl(web);
            else if(url.isRelative()&&url.path().isEmpty()&&!url.fragment().isEmpty())preview->scrollToAnchor(url.fragment());
        });
        auto command=[this](const QString &name,const QKeySequence &key,std::function<void()> fn){
            auto *action=new QAction(name,this);action->setShortcut(key);
            action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
            addAction(action);commands.append(action);
            connect(action,&QAction::triggered,this,[fn]{fn();});
        };
        command(QCoreApplication::translate("MdEdit", "加粗"),QKeySequence::Bold,[this]{formatSelection("**","**");});
        command(QCoreApplication::translate("MdEdit", "斜体"),QKeySequence::Italic,[this]{formatSelection("*","*");});
        command(QCoreApplication::translate("MdEdit", "行内代码"),QKeySequence("Ctrl+Shift+C"),[this]{formatSelection("`","`");});
        command(QCoreApplication::translate("MdEdit", "删除线"),{},[this]{formatSelection("~~","~~");});
        command(QCoreApplication::translate("MdEdit", "高亮"),{},[this]{formatSelection("==","==");});
        const QString basicTable="|  |  |\n| --- | --- |\n|  |  |\n\n";
        const auto insertTableAtLine=[this,basicTable](int offset){
            const auto text=markdown();
            offset=qBound(0,offset,int(text.size()));
            const int start=offset>0?text.lastIndexOf('\n',offset-1)+1:0;
            // Replace an empty target line so its existing newline does not
            // add another blank line after the table.
            const int end=start<text.size()&&text.at(start)=='\n'?start+1:start;
            replaceSource(start,end,basicTable,start,start);
        };
        preview->insertTableRequested=insertTableAtLine;
        command(QCoreApplication::translate("MdEdit", "插入表格"),QKeySequence("Ctrl+Alt+T"),[this,insertTableAtLine]{
            const auto range=selection();insertTableAtLine(qMin(range.first,range.second));
        });
        command(QCoreApplication::translate("MdEdit", "插入链接"),QKeySequence("Ctrl+K"),[this]{formatSelection("[","](url)");});
        command(QCoreApplication::translate("MdEdit", "插入内部链接…"),QKeySequence("Ctrl+Shift+L"),[this]{insertWikiLink();});
        commands.last()->setObjectName("insertWikiLinkAction");
        command(QCoreApplication::translate("MdEdit", "插入代码块"),{},[this]{
            const auto range=selection();
            const int a=qMin(range.first,range.second),b=qMax(range.first,range.second);
            const auto text=markdown();
            const QString prefix=a>0&&text[a-1]!='\n'?"\n":"";
            const QString suffix=b<text.size()&&text[b]!='\n'?"\n":"";
            const int start=a+prefix.size()+4;
            replaceSource(a,b,prefix+"```\n"+text.mid(a,b-a)+"\n```"+suffix,start,start+b-a);
        });
        command(QCoreApplication::translate("MdEdit", "复制段落 / 选区"),QKeySequence::Copy,[this]{clipboardParagraph(false);});
        command(QCoreApplication::translate("MdEdit", "剪切段落 / 选区"),QKeySequence::Cut,[this]{clipboardParagraph(true);});
        command(QCoreApplication::translate("MdEdit", "增加缩进"),QKeySequence("Ctrl+]"),[this]{indentSelection(false);});
        command(QCoreApplication::translate("MdEdit", "减少缩进"),QKeySequence("Ctrl+["),[this]{indentSelection(true);});
        command(QCoreApplication::translate("MdEdit", "查找…"),QKeySequence::Find,[this]{showFind(false);});
        command(QCoreApplication::translate("MdEdit", "替换…"),QKeySequence("Ctrl+H"),[this]{showFind(true);});
        command(QCoreApplication::translate("MdEdit", "删除当前行"),QKeySequence("Ctrl+Shift+K"),[this]{
            const auto r=selection();if(r.first!=r.second)return;
            const auto text=markdown();int a=r.first?text.lastIndexOf('\n',r.first-1)+1:0;
            int b=text.indexOf('\n',r.first);if(b<0){b=text.size();if(a>0)--a;}else ++b;
            replaceSource(a,b,{},a,a);
        });
        // Reuse the same commands as the edit menu and keyboard shortcuts.
        const auto populateSelectionMenu=[this](QMenu *menu){
            const auto range=selection();
            const QStringList names=range.first==range.second?
                QStringList{QCoreApplication::translate("MdEdit", "插入链接"),QCoreApplication::translate("MdEdit", "插入内部链接…"),QCoreApplication::translate("MdEdit", "插入代码块")}:QStringList{QCoreApplication::translate("MdEdit", "加粗"),QCoreApplication::translate("MdEdit", "斜体"),QCoreApplication::translate("MdEdit", "删除线"),QCoreApplication::translate("MdEdit", "高亮"),QCoreApplication::translate("MdEdit", "插入内部链接…")};
            menu->addSeparator();
            for(const auto &name:names){
                for(auto *action:commands)if(action->text()==name){menu->addAction(action);break;}
            }
        };
        preview->populateSelectionMenu=populateSelectionMenu;
        editor->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(editor,&QWidget::customContextMenuRequested,this,[this,populateSelectionMenu](const QPoint &pos){
            if(!editor->textCursor().hasSelection())editor->setTextCursor(editor->cursorForPosition(pos));
            auto *menu=editor->createStandardContextMenu();
            menu->setObjectName("editorContextMenu");
            populateSelectionMenu(menu);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            menu->popup(editor->viewport()->mapToGlobal(pos));
        });
        setStyleSheet(R"(MarkdownEditorWidget{background:#ffffff;color:#26232d;}QPlainTextEdit,QTextBrowser{border:0;selection-background-color:#e3d7f5;selection-color:#26232d;}QScrollBar:vertical{background:#ffffff;width:10px;}QScrollBar::handle:vertical{background:#a9a2b2;min-height:28px;border-radius:4px;}QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}QToolTip{color:#26232d;background:#f2eef7;})");
    applyBaseFontSize(14);
    render();
}

QString MarkdownEditorWidget::markdown() const { return editor->document()->toRawText().replace(QChar::ParagraphSeparator, '\n'); }

void MarkdownEditorWidget::enableOutline()
{
    if (outline) return;

    const QString title = QCoreApplication::translate("MdEdit", "目录");
    constexpr int collapsedWidth = 36;
    auto *panel = new QWidget(this);
    panel->setObjectName("markdownOutlinePanel");
    panel->setStyleSheet(R"(
        #markdownOutlinePanel { background: palette(base); }
        #markdownOutlineToggle { background: transparent; border: 1px solid transparent; border-radius: 5px; }
        #markdownOutlineToggle:hover, #markdownOutlineToggle:pressed { background: palette(alternate-base); }
        #markdownOutlineToggle:focus { border-color: palette(highlight); }
        #markdownOutline { background: palette(base); }
        #markdownOutline::item { padding: 2px 4px; border-radius: 4px; }
        #markdownOutline::item:hover { background: palette(alternate-base); }
        #markdownOutline::item:selected { background: palette(highlight); color: palette(highlighted-text); }
    )");
    auto *panelRow = new QHBoxLayout(panel);
    panelRow->setContentsMargins(0, 0, 0, 0);
    panelRow->setSpacing(0);
    auto *resizeHandle = outlineResizeHandle = new OutlineResizeHandle(panel);
    resizeHandle->setObjectName("markdownOutlineResizeHandle");
    resizeHandle->setFixedWidth(5);
    resizeHandle->setCursor(Qt::SplitHCursor);
    panelRow->addWidget(resizeHandle);
    auto *panelLayout = new QVBoxLayout;
    panelLayout->setContentsMargins(0, 4, 4, 4);
    panelLayout->setSpacing(4);
    panelRow->addLayout(panelLayout, 1);

    auto *headerWidget = new QWidget(panel);
    auto *header = new QHBoxLayout(headerWidget);
    header->setContentsMargins(0, 0, 0, 0);
    auto *heading = new QLabel(title, headerWidget);
    auto headingFont = heading->font();
    headingFont.setWeight(QFont::DemiBold);
    heading->setFont(headingFont);
    heading->setIndent(6);
    heading->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    header->addWidget(heading, 1);
    auto *toggle = new OutlineToggle(headerWidget);
    toggle->setObjectName("markdownOutlineToggle");
    toggle->setFixedSize(26, 26);
    toggle->setCheckable(true);
    toggle->setAutoRaise(true);
    header->addWidget(toggle, 0, Qt::AlignRight | Qt::AlignTop);
    headerWidget->setFixedHeight(toggle->height());
    panelLayout->addWidget(headerWidget, 0, Qt::AlignTop);

    outline = new QTreeWidget(panel);
    outline->setObjectName("markdownOutline");
    outline->setAccessibleName(title);
    outline->setHeaderHidden(true);
    outline->setFrameShape(QFrame::NoFrame);
    outline->setIndentation(19);
    outline->setUniformRowHeights(true);
    outline->setAnimated(true);
    outline->setMouseTracking(true);
    outline->setExpandsOnDoubleClick(false);
    outline->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    outline->header()->setMinimumSectionSize(0);
    panelLayout->addWidget(outline, 1);
    panel->setFixedWidth(outlineWidth);
    static_cast<QHBoxLayout *>(layout())->addWidget(panel);

    const auto boundedWidth = [this](int requested) {
        constexpr int minimumOutlineWidth = 144;
        const int editorSpace = qMax(240, pages->minimumSizeHint().width());
        return qBound(minimumOutlineWidth, requested, qMax(minimumOutlineWidth, width() - editorSpace));
    };
    resizeHandle->resizeOutline = [this, panel, boundedWidth](int requested) {
        outlineWidth = boundedWidth(requested);
        panel->setFixedWidth(outlineWidth);
        layout()->activate();
    };
    auto *slide = new QVariantAnimation(panel);
    slide->setDuration(180);
    slide->setEasingCurve(QEasingCurve::OutCubic);
    connect(slide, &QVariantAnimation::valueChanged, panel, [this, panel, heading](const QVariant &value) {
        const int width = value.toInt();
        panel->setFixedWidth(width);
        heading->setVisible(width >= 76);
        layout()->activate();
    });
    connect(slide, &QVariantAnimation::finished, panel, [this, toggle, resizeHandle] {
        outline->setVisible(toggle->isChecked());
        resizeHandle->setEnabled(toggle->isChecked());
    });
    connect(toggle, &QToolButton::toggled, panel, [this, panel, heading, toggle, slide, resizeHandle, boundedWidth](bool expanded) {
        const QString action = expanded ? QCoreApplication::translate("MdEdit", "收起目录")
                                        : QCoreApplication::translate("MdEdit", "展开目录");
        toggle->setAccessibleName(action);
        toggle->setToolTip(action);
        if (!expanded && outline->hasFocus()) toggle->setFocus(Qt::OtherFocusReason);
        slide->stop();
        const bool visible = panel->isVisible();
        const int target = expanded ? (visible ? boundedWidth(outlineWidth) : outlineWidth) : collapsedWidth;
        const int width = panel->width();
        if (!visible || width == target) {
            panel->setFixedWidth(target);
            heading->setVisible(expanded);
            outline->setVisible(expanded);
            resizeHandle->setEnabled(expanded);
            return;
        }
        resizeHandle->setEnabled(false);
        if (expanded) outline->show();
        {
            const QSignalBlocker block(slide);
            slide->setStartValue(width);
            slide->setEndValue(target);
        }
        slide->start();
    });
    toggle->setChecked(true);

    const auto jump = [this](QTreeWidgetItem *item) {
        const auto target = item->data(0, Qt::UserRole).value<QTextCursor>();
        if (target.isNull()) return;
        const int position = target.block().position();
        selectSource(position, position);
        if (isLiveMode()) {
            auto *bar = preview->verticalScrollBar();
            bar->setValue(bar->value() + preview->cursorRect().center().y() - preview->viewport()->height() / 2);
        } else {
            editor->centerCursor();
        }
    };
    connect(outline, &QTreeWidget::itemClicked, this, jump);
    connect(outline, &QTreeWidget::itemActivated, this, jump);

    outlineTimer.setSingleShot(true);
    outlineTimer.setInterval(150);
    connect(editor, &QPlainTextEdit::textChanged, this, [this] { outlineTimer.start(); });
    connect(&outlineTimer, &QTimer::timeout, this, &MarkdownEditorWidget::refreshOutline);
    refreshOutline();
}

void MarkdownEditorWidget::setOutlineDividerColors(const QColor &background, const QColor &line,
                                                  const QColor &hover, const QColor &pressed)
{
    if (!outlineResizeHandle) return;
    outlineResizeHandle->background = background;
    outlineResizeHandle->line = line;
    outlineResizeHandle->hover = hover;
    outlineResizeHandle->pressed = pressed;
    outlineResizeHandle->setProperty("dividerBackground", background);
    outlineResizeHandle->setProperty("dividerLine", line);
    outlineResizeHandle->setProperty("dividerHover", hover);
    outlineResizeHandle->setProperty("dividerPressed", pressed);
    outlineResizeHandle->update();
}

void MarkdownEditorWidget::refreshOutline()
{
    const QString source = markdown();
    const auto sections = scanHeadingSections(source, scanSpans(source));
    QSet<int> collapsed;
    const auto selected = outline->currentItem()
        ? outline->currentItem()->data(0, Qt::UserRole).value<QTextCursor>() : QTextCursor{};
    for (QTreeWidgetItemIterator it(outline); *it; ++it) {
        auto *item = *it;
        if (item->childCount() && !item->isExpanded())
            collapsed.insert(item->data(0, Qt::UserRole).value<QTextCursor>().block().position());
    }
    const int scroll = outline->verticalScrollBar()->value();
    outline->clear();
    QList<QPair<int, QTreeWidgetItem *>> parents;
    static const QRegularExpression closingMarkers(R"((?:^|[ \t])#+[ \t]*$)");
    QTreeWidgetItem *current = nullptr;
    for (const auto &section : sections) {
        QString label = source.mid(section.start, section.body - section.start).trimmed();
        label = label.mid(section.level).trimmed();
        label.remove(closingMarkers);
        label = label.trimmed();
        if (label.isEmpty()) continue;

        while (!parents.isEmpty() && parents.last().first >= section.level)
            parents.removeLast();
        auto *item = parents.isEmpty() ? new QTreeWidgetItem(outline)
                                       : new QTreeWidgetItem(parents.last().second);
        parents.append({section.level, item});
        item->setText(0, label);
        item->setToolTip(0, label);
        QTextCursor target(editor->document());
        target.setPosition(section.start + section.level);
        item->setData(0, Qt::UserRole, QVariant::fromValue(target));
        item->setExpanded(!collapsed.contains(section.start));
        if (!selected.isNull() && selected.block().position() == section.start)
            current = item;
    }
    if (!outline->topLevelItemCount()) {
        auto *empty = new QTreeWidgetItem(outline);
        empty->setText(0, QCoreApplication::translate("MdEdit", "没有标题"));
        empty->setDisabled(true);
    }
    // Restoring a selection inside a collapsed branch would open it again.
    for (auto *parent = current ? current->parent() : nullptr; parent; parent = parent->parent())
        if (!parent->isExpanded()) current = parent;
    if (current) outline->setCurrentItem(current);
    outline->verticalScrollBar()->setValue(scroll);
}

void MarkdownEditorWidget::setThemePalette(const QPalette &palette)
{
    setPalette(palette);
    setStyleSheet(QStringLiteral(R"(
        MarkdownEditorWidget { background: %1; color: %2; }
        QPlainTextEdit, QTextBrowser {
            border: 0; background: %1; color: %2;
            selection-background-color: %3; selection-color: %4;
        }
        QScrollBar:vertical { background: %1; width: 8px; }
        QScrollBar::handle:vertical { background: %5; min-height: 28px; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QToolTip { background: %6; color: %2; }
    )").arg(palette.color(QPalette::Base).name(), palette.color(QPalette::Text).name(),
             palette.color(QPalette::Highlight).name(), palette.color(QPalette::HighlightedText).name(),
             palette.color(QPalette::Mid).name(), palette.color(QPalette::AlternateBase).name()));
    editor->setThemePalette(palette);
    highlighter->setThemePalette(palette);
    preview->setThemePalette(palette);
    preview->refreshAppearance();
}

QTextDocument *MarkdownEditorWidget::document() const { return editor->document(); }
void MarkdownEditorWidget::setMarkdown(const QString &text){
    resetWikiNavigation();
    editor->setPlainText(text);editor->document()->setModified(false);
    timer.stop();
    if (outline) {
        outlineTimer.stop();
        outline->clear();
        refreshOutline();
    }
    editor->verticalScrollBar()->setValue(0);
    if(isLiveMode()){
        preview->document()->setBaseUrl(baseUrl);
        preview->setSource(markdown(),true);
    }
}
void MarkdownEditorWidget::setMarkdown(const QString &text,const QUrl &url){
    baseUrl=url;
    setMarkdown(text);
}
void MarkdownEditorWidget::setBaseUrl(const QUrl &url){baseUrl=url;resetWikiNavigation();render();}
bool MarkdownEditorWidget::isLiveMode() const {return previewAction->isChecked();}
void MarkdownEditorWidget::setLiveMode(bool enabled){previewAction->setChecked(enabled);}
void MarkdownEditorWidget::applyBaseFontSize(int size){
    baseFontSize=qBound(9,size,30);
        const auto range=selection();
        const bool modified=editor->document()->isModified();
        const QSignalBlocker blockEditor(editor);
        QFont ui=defaultUiFont;
        ui.setPointSizeF(qMax(9.0,(ui.pointSizeF()>0?ui.pointSizeF():13)+baseFontSize-13));
        setFont(ui);
        editor->setFont(QFont(editorFont,baseFontSize+1));
        editor->setTabStopDistance(QFontMetricsF(editor->font()).horizontalAdvance(' ')*4);
        preview->setFont(QFont(previewFont,baseFontSize+2));
        preview->refreshAppearance();
        static_cast<NumberedEditor<QPlainTextEdit> *>(editor)->refreshLineNumbers();
        preview->refreshLineNumbers();
        selectSource(range.first,range.second);
        editor->document()->setModified(modified);
    }
QPair<int,int> MarkdownEditorWidget::selection() const{
        if(isLiveMode())return preview->sourceSelection();
        const auto c=editor->textCursor();return {c.anchor(),c.position()};
    }

void MarkdownEditorWidget::selectSource(int anchor,int position){
        QTextCursor c(editor->document());c.setPosition(anchor);c.setPosition(position,QTextCursor::KeepAnchor);
        editor->setTextCursor(c);
        if(isLiveMode()){render();preview->restoreSourceSelection(anchor,position);}
        else editor->ensureCursorVisible();
    }

void MarkdownEditorWidget::replaceSource(int start,int end,const QString &text,int anchor,int position){
        QTextCursor c(editor->document());c.setPosition(start);c.setPosition(end,QTextCursor::KeepAnchor);
        c.beginEditBlock();c.insertText(text);c.endEditBlock();selectSource(anchor,position);
    }

void MarkdownEditorWidget::formatSelection(const QString &left,const QString &right){
        if(isLiveMode()&&preview->formatNativeSelection(left,right))return;
        const auto range=selection();int a=qMin(range.first,range.second),b=qMax(range.first,range.second);
        const auto text=markdown();
        if(a>=left.size()&&text.mid(a-left.size(),left.size())==left&&text.mid(b,right.size())==right){
            replaceSource(a-left.size(),b+right.size(),text.mid(a,b-a),a-left.size(),b-left.size());
        }else{
            replaceSource(a,b,left+text.mid(a,b-a)+right,a+left.size(),b+left.size());
        }
    }

void MarkdownEditorWidget::clipboardParagraph(bool cut){
        if(isLiveMode()&&preview->clipboardNativeCell(cut))return;
        const auto range=selection();int a=qMin(range.first,range.second),b=qMax(range.first,range.second);
        const auto text=markdown();
        if(a==b){a=a?text.lastIndexOf('\n',a-1)+1:0;b=text.indexOf('\n',b);if(b<0)b=text.size();else ++b;}
        QApplication::clipboard()->setText(text.mid(a,b-a));
        if(cut)replaceSource(a,b,{},a,a);
    }

void MarkdownEditorWidget::indentSelection(bool outdent){
        const auto range=selection();int a=qMin(range.first,range.second),b=qMax(range.first,range.second);
        const auto text=markdown();
        int start=a?text.lastIndexOf('\n',a-1)+1:0;
        int last=b>a&&text[b-1]=='\n'?b-1:b;
        int end=text.indexOf('\n',last);if(end<0)end=text.size();
        auto lines=text.mid(start,end-start).split('\n');
        int na=a,nb=b,lineStart=start;
        for(auto &line:lines){
            const int length=line.size();
            int change=4;
            if(outdent){
                int removed=0;
                if(line.startsWith('\t')) removed=1;
                else while(removed<4&&removed<length&&line[removed]==' ') ++removed;
                line.remove(0,removed);
                change=-removed;
            }else line.prepend("    ");
            auto shift=[lineStart,change](int position){
                return position<lineStart ? 0 : qMax(change,lineStart-position);
            };
            na+=shift(a);
            nb+=shift(b);
            lineStart+=length+1;
        }
        replaceSource(start,end,lines.join('\n'),range.first<=range.second?na:nb,range.first<=range.second?nb:na);
    }

void MarkdownEditorWidget::showFind(bool replace){
        auto *dialog=new QDialog(this);dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(replace?QCoreApplication::translate("MdEdit", "查找和替换"):QCoreApplication::translate("MdEdit", "查找"));
        auto *layout=new QFormLayout(dialog);auto *query=new QLineEdit;auto *replacement=replace ? new QLineEdit(dialog) : nullptr;
        query->setObjectName("findQuery");
        if(replacement)replacement->setObjectName("findReplacement");
        const auto r=selection();query->setText(markdown().mid(qMin(r.first,r.second),qAbs(r.second-r.first)));
        layout->addRow(QCoreApplication::translate("MdEdit", "查找"),query);if(replace)layout->addRow(QCoreApplication::translate("MdEdit", "替换为"),replacement);
        auto *sensitive=new QCheckBox(QCoreApplication::translate("MdEdit", "区分大小写"));layout->addRow(sensitive);
        auto *message=new QLabel;layout->addRow(message);
        auto find=[this,query,sensitive,message](bool backwards){
            if(query->text().isEmpty())return;
            const auto r=selection();QTextCursor from(editor->document());
            from.setPosition(backwards?qMin(r.first,r.second):qMax(r.first,r.second));
            QTextDocument::FindFlags flags;if(sensitive->isChecked())flags|=QTextDocument::FindCaseSensitively;
            if(backwards)flags|=QTextDocument::FindBackward;
            auto hit=editor->document()->find(query->text(),from,flags);
            if(hit.isNull()){from.movePosition(backwards?QTextCursor::End:QTextCursor::Start);hit=editor->document()->find(query->text(),from,flags);}
            message->setText(hit.isNull()?QCoreApplication::translate("MdEdit", "未找到匹配项"):"");
            if(!hit.isNull())selectSource(hit.selectionStart(),hit.selectionEnd());
        };
        auto *next=new QPushButton(QCoreApplication::translate("MdEdit", "下一个"));next->setDefault(true);layout->addRow(next);
        connect(next,&QPushButton::clicked,dialog,[find]{find(false);});
        auto *previous=new QPushButton(QCoreApplication::translate("MdEdit", "上一个"));layout->addRow(previous);
        connect(previous,&QPushButton::clicked,dialog,[find]{find(true);});
        if(replace){
            auto *one=new QPushButton(QCoreApplication::translate("MdEdit", "替换"));layout->addRow(one);
            connect(one,&QPushButton::clicked,dialog,[this,query,replacement,sensitive,find]{
                const auto r=selection();const int a=qMin(r.first,r.second),b=qMax(r.first,r.second);
                if(a!=b&&!query->text().isEmpty()&&markdown().mid(a,b-a).compare(query->text(),sensitive->isChecked()?Qt::CaseSensitive:Qt::CaseInsensitive)==0)
                    replaceSource(a,b,replacement->text(),a,a+replacement->text().size());
                find(false);
            });
            auto *all=new QPushButton(QCoreApplication::translate("MdEdit", "全部替换"));layout->addRow(all);
            connect(all,&QPushButton::clicked,dialog,[this,query,replacement,sensitive,message]{
                if(query->text().isEmpty())return;
                const auto before=markdown();auto after=before;
                const auto cs=sensitive->isChecked()?Qt::CaseSensitive:Qt::CaseInsensitive;
                int count=0;qsizetype offset=0;
                while((offset=after.indexOf(query->text(),offset,cs))>=0){++count;offset+=query->text().size();}
                after.replace(query->text(),replacement->text(),cs);
                if(after!=before)replaceSource(0,before.size(),after,0,0);
                message->setText(QCoreApplication::translate("MdEdit", "已替换 %1 处").arg(count));
            });
        }
        dialog->open();query->setFocus();query->selectAll();
    }


void MarkdownEditorWidget::render(){
    const int scroll=preview->verticalScrollBar()->value();
    preview->document()->setBaseUrl(baseUrl);
    preview->setSource(markdown());preview->verticalScrollBar()->setValue(scroll);
}
