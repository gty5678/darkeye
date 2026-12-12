#include "editor/markdown_editor_widget.h"
#include "editor/live_editor.h"
#include "markdown/renderer.h"
#include "markdown/scanner.h"
#include <QTemporaryDir>
#include <QTextTable>

static bool dragAcrossRenderedBlocks(){
    QTemporaryDir files;
    QImage image(180,120,QImage::Format_RGB32);
    image.fill(Qt::blue);
    if(!files.isValid()||!image.save(files.filePath("picture.png")))return false;

    LiveEditor live;
    live.resize(640,520);
    live.document()->setBaseUrl(QUrl::fromLocalFile(files.path()+"/"));
    const QString source="Opening paragraph\n\n![picture](picture.png)\n\n- First item\n- **Second item**\n\nClosing paragraph";
    live.setSource(source);
    live.show();
    QEventLoop loop;
    QTimer::singleShot(150,&loop,&QEventLoop::quit);
    loop.exec();

    const QString rendered=live.toPlainText();
    const int picture=rendered.indexOf(QChar::ObjectReplacementCharacter);
    if(picture<0||!rendered.contains("Second item")||rendered.contains("**Second item**"))return false;
    auto pointAt=[&](int position){
        QTextCursor cursor(live.document());
        cursor.setPosition(position);
        return live.cursorRect(cursor).topLeft()+QPoint(0,live.cursorRect(cursor).height()/2);
    };
    auto sendMouse=[&](QEvent::Type type,QPoint point,Qt::MouseButton button,Qt::MouseButtons buttons){
        QMouseEvent event(type,point,live.viewport()->mapToGlobal(point),button,buttons,Qt::NoModifier);
        QApplication::sendEvent(live.viewport(),&event);
    };
    const QPoint top=pointAt(3),bottom=pointAt(rendered.indexOf("Closing")+4);
    const int start=3,end=source.indexOf("Closing")+4;
    for(bool forward:{true,false}){
        const QPoint from=forward?top:bottom,to=forward?bottom:top;
        sendMouse(QEvent::MouseButtonPress,from,Qt::LeftButton,Qt::LeftButton);
        sendMouse(QEvent::MouseMove,pointAt(picture+1),Qt::NoButton,Qt::LeftButton);
        if(live.toPlainText()!=rendered||!live.textCursor().hasSelection())return false;
        sendMouse(QEvent::MouseMove,to,Qt::NoButton,Qt::LeftButton);
        if(live.toPlainText()!=rendered)return false;
        sendMouse(QEvent::MouseButtonRelease,to,Qt::LeftButton,Qt::NoButton);
        const auto expected=forward?qMakePair(start,end):qMakePair(end,start);
        if(live.sourceSelection()!=expected||live.markdown()!=source){
            qWarning()<<"Mixed-block drag selection"<<forward<<live.sourceSelection()<<expected;
            return false;
        }
        live.copy();
        if(QApplication::clipboard()->text()!=source.mid(start,end-start))return false;
        live.setSource(source,true);
    }
    return true;
}

static bool openingHeadingStaysRendered(MarkdownEditorWidget &editor,const QString &source){
    editor.setMarkdown(source);
    auto *live=editor.findChild<QTextBrowser *>("markdownPreview");
    auto rendered=[live]{
        const auto first=live->document()->begin();
        return first.text()=="Heading"&&first.blockFormat().headingLevel()==2;
    };
    if(!rendered())return false;
    QFocusEvent focusIn(QEvent::FocusIn,Qt::OtherFocusReason);
    QApplication::sendEvent(live,&focusIn);
    if(!rendered())return false;
    QFocusEvent focusOut(QEvent::FocusOut,Qt::OtherFocusReason);
    QApplication::sendEvent(live,&focusOut);

    QEventLoop loop;
    QTimer::singleShot(120,&loop,&QEventLoop::quit);
    loop.exec();
    if(!rendered()||!live->toPlainText().endsWith("Tail")||editor.markdown()!=source)return false;

    QApplication::sendEvent(live,&focusIn);
    QKeyEvent type(QEvent::KeyPress,Qt::Key_X,Qt::NoModifier,"x");
    QApplication::sendEvent(live,&type);
    return editor.markdown()=="## x"+source.mid(3);
}

int main(int argc,char **argv){
    QApplication app(argc,argv);
    const QString source="# Heading\n\n**Bold** and $x$\n\n| A | B |\n| --- | --- |\n| 1 | 2 |\n";
    MarkdownEditorWidget editor;
    const QString spaced=QStringLiteral("one\u00a0two\nthree");
    editor.setMarkdown(spaced);
    for(bool live:{false,true}){
        editor.setLiveMode(live);
        if(editor.markdown()!=spaced)return 14;
    }
    editor.setLiveMode(false);
    editor.setMarkdown("    one\n    two");
    editor.selectSource(10,2);
    editor.indentSelection(true);
    if(editor.markdown()!="one\ntwo"||editor.selection()!=qMakePair(4,0))return 15;
    editor.setMarkdown(source);
    for(bool live:{true,false,true}){
        editor.setLiveMode(live);
        if(editor.markdown()!=source)return 1;
    }
    QTextDocument document;QStringList errors;
    if(renderMarkdown(&document,source,errors)!=0||!errors.isEmpty())return 2;
    if(!document.toPlainText().contains("$x$"))return 3;
    bool table=false;
    for(auto *frame:document.rootFrame()->childFrames())table|=qobject_cast<QTextTable *>(frame)!=nullptr;
    if(!table)return 4;
    if(!scanSpans("$x$ and $$y$$").isEmpty())return 5;
    for(const auto &extension:{"png","jpg","jpeg","bmp","gif"})
        if(!mdedit::ResourceResolver::isImageResource(QUrl::fromLocalFile(QString("/tmp/test.")+extension)))return 6;
    for(const auto &extension:{"svg","webp","tif","tiff","pdf"})
        if(mdedit::ResourceResolver::isPreviewResource(QUrl::fromLocalFile(QString("/tmp/test.")+extension)))return 7;
    const QString heading="## Heading\n\n";
    if(!openingHeadingStaysRendered(editor,heading+"Tail"))return 8;
    if(!openingHeadingStaysRendered(editor,heading+QString("Body paragraph.\n\n").repeated(400)+"Tail"))return 9;
    for(int level=1;level<=6;++level){
        const QString markers=QString(level,'#');
        for(const QString &title:{markers+" Heading",markers,markers+"Heading"}){
            for(const QString &last:{QString("- **Second**"),QString("-**Second**")}){
                LiveEditor live;
                const QString tightList=title+"\n- **First**\n"+last;
                live.setSource(tightList);
                for(const QString &item:{QString("First"),QString("Second")}){
                    const QString other=item=="First"?"Second":"First";
                    const int position=live.toPlainText().indexOf(item);
                    if(position<0)return 10;
                    auto caret=live.textCursor();
                    caret.setPosition(position+2);
                    live.setTextCursor(caret);
                    if(live.toPlainText().contains("**"+item+"**")&&
                       !live.toPlainText().contains("**"+other+"**")&&live.markdown()==tightList)continue;
                    qWarning()<<tightList<<live.toPlainText();
                    return 11;
                }
                if(title==markers+" Heading"){
                    auto caret=live.textCursor();
                    caret.setPosition(live.toPlainText().indexOf("Heading")+2);
                    live.setTextCursor(caret);
                    if(!live.toPlainText().startsWith(title+"\n")||
                       live.toPlainText().contains("**")||live.markdown()!=tightList)return 12;
                }
            }
        }
    }
    if(!dragAcrossRenderedBlocks())return 13;
    return 0;
}
