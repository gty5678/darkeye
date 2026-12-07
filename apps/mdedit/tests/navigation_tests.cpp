#include "editor/live_editor.h"
#include "markdown/scanner.h"
#include "latex.h"
#include <iostream>

int main(int argc,char **argv){
    QApplication app(argc,argv);
    tex::LaTeX::init(formulaResourcePath().toStdString());
    for(const auto modifiers:{Qt::KeyboardModifiers(Qt::NoModifier),Qt::KeyboardModifiers(Qt::KeypadModifier)}){
        LiveEditor editor;editor.resize(640,360);editor.show();
        const QString text="plain\n\n# Heading\n\n> quote\n\n- item\n\nlast";
        QList<int> starts{0};
        for(int i=0;i<text.size();++i)if(text[i]=='\n')starts.append(i+1);
        editor.setSource(text);
        for(int direction:{1,-1}){
            const int first=direction==1?0:starts.size()-1;
            editor.restoreSourceSelection(starts[first],starts[first]);
            for(int i=first+direction;i>=0&&i<starts.size();i+=direction){
                QKeyEvent key(QEvent::KeyPress,direction==1?Qt::Key_Down:Qt::Key_Up,modifiers);
                QApplication::sendEvent(&editor,&key);
                if(editor.sourceSelection()!=qMakePair(starts[i],starts[i])||editor.markdown()!=text){
                    std::cerr<<"Block navigation failed at source "<<starts[i]<<" modifiers "<<int(modifiers)<<'\n';return 1;
                }
            }
        }
        // A short item must not reset the preferred column for the next item.
        const QString list="- aaaaaa\n- a\n- aaaaaa";
        editor.setSource(list);editor.restoreSourceSelection(5,5);
        for(int expected:{12,18}){
            QKeyEvent key(QEvent::KeyPress,Qt::Key_Down,modifiers);
            QApplication::sendEvent(&editor,&key);
            if(editor.sourceSelection()!=qMakePair(expected,expected))return 2;
        }
        for(int expected:{12,5}){
            QKeyEvent key(QEvent::KeyPress,Qt::Key_Up,modifiers);
            QApplication::sendEvent(&editor,&key);
            if(editor.sourceSelection()!=qMakePair(expected,expected)||editor.markdown()!=list)return 3;
        }
        // Prefix characters are editable, including the space after a marker.
        const QString tasks="- [ ] first\n- [x] second\n- [ ] third";
        editor.setSource(tasks);editor.restoreSourceSelection(3,3);
        const int second=tasks.indexOf('\n')+1,third=tasks.lastIndexOf('\n')+1;
        for(int expected:{second+3,third+3}){
            QKeyEvent key(QEvent::KeyPress,Qt::Key_Down,modifiers);
            QApplication::sendEvent(&editor,&key);
            if(editor.sourceSelection()!=qMakePair(expected,expected)||editor.markdown()!=tasks)return 4;
        }
        // Enter and leave inline source in both directions without getting stuck.
        for(const QString &token:{QString("**bold**"),QString("`code`"),QString("$x$"),QString("~~strike~~")}){
            const QString source="before "+token+" after";
            editor.setSource(source);editor.restoreSourceSelection(0,0);
            for(int direction:{1,-1}){
                int previous=editor.sourceSelection().second;
                const int end=direction==1?source.size():0;
                for(int steps=0;previous!=end&&steps<source.size()+4;++steps){
                    QKeyEvent key(QEvent::KeyPress,direction==1?Qt::Key_Right:Qt::Key_Left,modifiers);
                    QApplication::sendEvent(&editor,&key);
                    const int now=editor.sourceSelection().second;
                    if((now-previous)*direction<=0||editor.markdown()!=source)return 5;
                    previous=now;
                }
                if(previous!=end)return 6;
            }
        }
    }
    for(const QString &source:{QString("before **bold** after"),QString("# heading\n\nparagraph"),QString("- first\n- second")}){
        LiveEditor editor;editor.resize(640,360);editor.show();editor.setSource(source);
        for(bool backwards:{false,true}){
            const int anchor=backwards?source.size():0,position=backwards?0:source.size();
            editor.restoreSourceSelection(anchor,position);
            QKeyEvent shrink(QEvent::KeyPress,backwards?Qt::Key_Right:Qt::Key_Left,Qt::ShiftModifier);
            QApplication::sendEvent(&editor,&shrink);
            const int expected=position+(backwards?1:-1);
            if(editor.sourceSelection()!=qMakePair(anchor,expected)){
                qWarning()<<"shrink range"<<source<<backwards<<editor.sourceSelection();return 8;
            }
        }
    }
    for(const QString &source:{QString("before **bold** after"),QString("# heading\n\nparagraph"),
            QString("- first\n- second"),QString("before\n\n```cpp\ncode\n```\n\nafter")}){
        LiveEditor editor;editor.resize(640,360);editor.show();
        for(const auto range:{qMakePair(0,int(source.size())),qMakePair(2,int(source.size())-2),qMakePair(0,7)}){
            for(bool backwards:{false,true})for(int key:{int(Qt::Key_Backspace),int(Qt::Key_Delete),int(Qt::Key_X)}){
                editor.setSource(source);
                editor.restoreSourceSelection(backwards?range.second:range.first,backwards?range.first:range.second);
                QKeyEvent edit(QEvent::KeyPress,key,Qt::NoModifier,key==Qt::Key_X?"X":"");
                QApplication::sendEvent(&editor,&edit);
                QString expected=source;expected.replace(range.first,range.second-range.first,key==Qt::Key_X?"X":"");
                if(editor.markdown()!=expected){qWarning()<<"replace range"<<source<<range<<backwards<<key<<editor.markdown();return 9;}
            }
            for(bool backwards:{false,true})for(int key:{int(Qt::Key_Left),int(Qt::Key_Right)}){
                editor.setSource(source);
                editor.restoreSourceSelection(backwards?range.second:range.first,backwards?range.first:range.second);
                QKeyEvent collapse(QEvent::KeyPress,key,Qt::NoModifier);
                QApplication::sendEvent(&editor,&collapse);
                const int expected=key==Qt::Key_Left?range.first:range.second;
                if(editor.sourceSelection()!=qMakePair(expected,expected)){
                    qWarning()<<"collapse range"<<source<<range<<backwards<<key<<editor.sourceSelection();return 10;
                }
            }
        }
    }
    // Deleting the last code character must keep surrounding previews rendered.
    for(const QString &delimiter:{QString("`"),QString("``")}){
        for(int key:{Qt::Key_Backspace,Qt::Key_Delete}){
            LiveEditor editor;editor.resize(640,360);editor.show();
            const QString prefix="**before** ";
            const QString body="int sxd";
            editor.setSource(prefix+delimiter+body+delimiter+" **after**");
            const int start=prefix.size()+delimiter.size();
            const int caret=key==Qt::Key_Backspace?start+body.size():start;
            editor.restoreSourceSelection(caret,caret);
            for(int remaining=body.size();remaining>0;--remaining){
                QKeyEvent remove(QEvent::KeyPress,key,Qt::NoModifier);
                QApplication::sendEvent(&editor,&remove);
                const QString expectedBody=key==Qt::Key_Backspace?body.left(remaining-1):body.right(remaining-1);
                if(editor.markdown()!=prefix+delimiter+expectedBody+delimiter+" **after**"||
                   editor.toPlainText().contains("**")){
                    qWarning()<<"inline code deletion"<<delimiter<<key<<remaining<<editor.toPlainText();return 10;
                }
            }
            QKeyEvent type(QEvent::KeyPress,Qt::Key_X,Qt::NoModifier,"x");
            QApplication::sendEvent(&editor,&type);
            if(editor.markdown()!=prefix+delimiter+"x"+delimiter+" **after**"||
               editor.sourceSelection()!=qMakePair(start+1,start+1)||editor.toPlainText().contains("**"))return 11;
        }
    }
    // Empty code delimiters remain local when a paragraph is activated again.
    for(const QString &paragraph:{QString("plain `` text"),QString("left **before** `` **after** right")}){
        LiveEditor editor;editor.resize(640,360);editor.show();
        const QString source=paragraph+"\n\nOther block";
        editor.setSource(source);
        for(int at:{0,int(paragraph.indexOf("``"))+1,int(paragraph.size())-1}){
            editor.restoreSourceSelection(source.size(),source.size());
            editor.restoreSourceSelection(at,at);
            if(editor.markdown()!=source||editor.toPlainText().contains("**")){
                qWarning()<<"empty code activation"<<at<<editor.toPlainText();return 12;
            }
        }
    }
    // Unmatched backticks cannot consume blank lines and following blocks.
    for(const QString &separator:{QString("\n\n"),QString("\n \t\n")}){
        const QString source="left `` right"+separator+"# Heading\n\n**bold**\n\nLater ``code`` text";
        const auto spans=scanSpans(source);
        if(spans.size()!=1||spans.first().start!=source.indexOf("``code``")||spans.first().length!=8){
            qWarning()<<"cross paragraph code span";return 13;
        }
        LiveEditor editor;editor.resize(640,360);editor.show();editor.setSource(source);
        editor.restoreSourceSelection(6,6);
        if(editor.toPlainText().contains("# Heading")||editor.toPlainText().contains("**bold**")||
           editor.markdown()!=source){qWarning()<<"cross paragraph preview"<<editor.toPlainText();return 14;}
    }
    // Soft line breaks within a paragraph still belong to the same code span.
    const auto wrapped=scanSpans("left ``one\ntwo`` right");
    if(wrapped.size()!=1||wrapped.first().length!=11)return 15;
    // Restoring a range must keep its exact endpoints and direction.
    for(const QString &source:{QString("before **bold** after"),QString("# heading\n\nparagraph"),
            QString("- first\n- second"),QString("before\n\n```cpp\ncode\n```\n\nafter")}){
        LiveEditor editor;editor.resize(640,360);editor.show();editor.setSource(source);
        for(int anchor=0;anchor<=source.size();++anchor)for(int position=0;position<=source.size();++position){
            editor.restoreSourceSelection(anchor,position);
            if(editor.sourceSelection()!=qMakePair(anchor,position)){
                qWarning()<<"restore range"<<source<<anchor<<position<<"got"<<editor.sourceSelection();return 7;
            }
        }
    }
    for(const QString &start:{QString("- alpha\n- beta"),QString("1. alpha\n2. beta"),
                              QString("- alpha\n  - beta"),QString("- alpha\n- [x] beta"),
                              QString("- alpha\n- beta\n  continuation"),
                              QString("1. alpha\n2. beta\n   continuation\n3. gamma")}){
        for(const QString &separator:{QString("\n"),QString("\n\n")}){
            LiveEditor editor;
            editor.resize(640,360);
            editor.show();
            const QString text=start+separator+"plain paragraph\nnext line";
            editor.setSource(text);
            const auto item=editor.document()->find("beta");
            const auto paragraph=editor.document()->find("plain paragraph");
            if(item.isNull()||!item.block().textList()||paragraph.isNull()||paragraph.block().textList()||
               editor.markdown()!=text){
                qWarning()<<"paragraph after list"<<text<<editor.toPlainText();
                return 21;
            }
            const auto continuation=editor.document()->find("continuation");
            if(!continuation.isNull()&&continuation.block()!=item.block()&&continuation.block().textList()){
                qWarning()<<"list marker on a continuation"<<text;
                return 22;
            }
            const auto lastItem=editor.document()->find("gamma");
            if(text.contains("gamma")&&(lastItem.isNull()||!lastItem.block().textList()||
               lastItem.block().textList()->format().start()!=3))return 24;
            const int position=text.indexOf("plain paragraph");
            editor.restoreSourceSelection(position,position);
            if(editor.textCursor().block().textList()||editor.sourceSelection()!=qMakePair(position,position)||
               editor.markdown()!=text)return 23;
        }
    }
    for(const QString &prefix:{QString("- "),QString("  - "),QString("1. "),QString("- [ ] ")}){
        LiveEditor editor;
        editor.resize(700,400);
        editor.show();
        const QString label="website";
        const QString row=prefix+"[website](https://example.com/) description";
        const QString text="- previous\n"+row+"\n- next";
        editor.setSource(text);
        const int rowStart=text.indexOf('\n')+1;
        const auto preview=editor.document()->find(label);
        if(preview.isNull()||!preview.block().textList())return 25;
        const int bodyX=editor.cursorRect(QTextCursor(preview.block())).left();
        for(bool wholeDocument:{false,true}){
            const int start=wholeDocument?0:rowStart,end=wholeDocument?int(text.size()):rowStart+int(row.size());
            if(wholeDocument)editor.selectAll();
            else{
                auto selection=editor.document()->find(label);
                selection.setPosition(selection.selectionStart());
                selection.movePosition(QTextCursor::EndOfBlock,QTextCursor::KeepAnchor);
                editor.setTextCursor(selection);
            }
            const auto syntax=editor.document()->find("[website]");
            if(syntax.isNull()||syntax.block().textList())return 26;
            QTextCursor body(editor.document());body.setPosition(syntax.selectionStart());
            if(qAbs(editor.cursorRect(body).left()-bodyX)>1||
               editor.sourceSelection()!=qMakePair(start,end)||editor.markdown()!=text){
                qWarning()<<"list source alignment"<<prefix<<wholeDocument<<bodyX<<editor.cursorRect(body).left();
                return 27;
            }
            editor.restoreSourceSelection(0,0);
        }
    }
    for(const QString &body:{QString("[website](https://example.com/) description after link"),
                             QString("**note** <https://example.com/> description after link"),
                             QString(R"(https\://example.com/ description after link)")}){
        LiveEditor editor;
        editor.resize(700,400);
        editor.show();
        const QString text="Heading\n\n- "+body+"\n- following item";
        editor.setSource(text);
        const auto description=editor.document()->find("after link");
        if(description.isNull())return 28;
        QTextCursor hit=description;
        hit.setPosition(description.selectionStart()+2);
        const QPoint point=editor.cursorRect(hit).center();
        const QPoint global=editor.viewport()->mapToGlobal(point);
        QMouseEvent press(QEvent::MouseButtonPress,point,global,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(),&press);
        QMouseEvent release(QEvent::MouseButtonRelease,point,global,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(),&release);
        const QString label=body.startsWith('[')?"website":"https://example.com/";
        const auto link=editor.document()->find(label);
        if(link.isNull()||!link.charFormat().isAnchor()||editor.toPlainText().contains("[website]")){
            qWarning()<<"editing after a list link exposed it"<<editor.toPlainText();
            return 29;
        }
        const int position=text.indexOf("after link")+2;
        QKeyEvent type(QEvent::KeyPress,Qt::Key_X,Qt::NoModifier,"X");
        QApplication::sendEvent(&editor,&type);
        QString edited=text;
        edited.insert(position,'X');
        if(editor.markdown()!=edited||editor.sourceSelection()!=qMakePair(position+1,position+1))return 30;
        const int linkEnd=edited.indexOf(" description");
        editor.restoreSourceSelection(linkEnd,linkEnd);
        for(const auto [key,expected]:{qMakePair(Qt::Key_Left,linkEnd-1),qMakePair(Qt::Key_Right,linkEnd)}){
            QKeyEvent move(QEvent::KeyPress,key,Qt::NoModifier);
            QApplication::sendEvent(&editor,&move);
            if(editor.sourceSelection()!=qMakePair(expected,expected)||editor.markdown()!=edited)return 31;
        }
        if(!editor.document()->find(label).charFormat().isAnchor())return 32;

    }
    for(const QString &before:{QString(),QString("intro\n\n"),QString("- first\n")}){
        LiveEditor editor;
        editor.resize(640,360);
        editor.show();
        editor.setSource(before);
        editor.restoreSourceSelection(before.size(),before.size());
        auto key=[&](int code,const QString &text={}){
            QKeyEvent event(QEvent::KeyPress,code,Qt::NoModifier,text);
            QApplication::sendEvent(&editor,&event);
        };
        key(Qt::Key_Minus,"-");
        if(editor.markdown()!=before+"-"||editor.textCursor().block().textList())return 33;
        key(Qt::Key_Space," ");
        if(editor.markdown()!=before+"- "||!editor.textCursor().block().textList()||
           !editor.textCursor().block().text().isEmpty()||
           editor.sourceSelection()!=qMakePair(int(before.size())+2,int(before.size())+2)){
            qWarning()<<"list shortcut"<<before<<editor.markdown()<<editor.toPlainText()<<editor.sourceSelection();
            return 34;
        }
        key(Qt::Key_Backspace);
        if(editor.markdown()!=before+"-"||editor.textCursor().block().textList())return 38;
        key(Qt::Key_Space," ");
        if(editor.markdown()!=before+"- "||!editor.textCursor().block().textList())return 39;
        key(Qt::Key_A,"a");
        if(editor.markdown()!=before+"- a"||!editor.textCursor().block().textList()||
           editor.textCursor().block().text()!="a")return 35;
        key(Qt::Key_Return);
        if(editor.markdown()!=before+"- a\n- "||!editor.textCursor().block().textList()||
           !editor.textCursor().block().text().isEmpty())return 36;
        key(Qt::Key_Return);
        if(editor.markdown()!=before+"- a\n"||editor.textCursor().block().textList())return 37;
    }
    for(const QString &text:{QString("ordinary -"),QString("```text\n-\n```")}){
        LiveEditor editor;
        editor.resize(640,360);
        editor.show();
        editor.setSource(text);
        const int position=text.indexOf('-')+1;
        editor.restoreSourceSelection(position,position);
        QKeyEvent space(QEvent::KeyPress,Qt::Key_Space,Qt::NoModifier," ");
        QApplication::sendEvent(&editor,&space);
        QString edited=text;
        edited.insert(position,' ');
        if(editor.markdown()!=edited||editor.textCursor().block().textList())return 40;
    }
    {
        LiveEditor editor;
        editor.resize(640,500);
        editor.document()->setDocumentMargin(40);
        editor.show();
        const QString source="# Parent\n## Child\n### Detail\n#### Leaf\n"
            "leaf body\n```md\n# Code sample\n```\n"
            "#### Sibling\nsibling body\n# Next\nnext body";
        editor.setSource(source,true);
        auto clickFold=[&](const QString &label){
            const auto title=editor.document()->find(label);
            if(title.isNull())return false;
            const QPointF point(19,editor.cursorRect(title).center().y());
            QMouseEvent press(QEvent::MouseButtonPress,point,point,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(editor.viewport(),&press);
            QMouseEvent release(QEvent::MouseButtonRelease,point,point,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(editor.viewport(),&release);
            return editor.markdown()==source;
        };
        auto visible=[&](const QString &label){return editor.toPlainText().contains(label);};
        const int outside=source.indexOf("next body")+4;
        editor.restoreSourceSelection(outside,outside);
        for(bool folded:{true,false}){
            if(!clickFold("Parent")||visible("leaf body")==folded||
               editor.sourceSelection()!=qMakePair(outside,outside)){
                qWarning()<<"fold moved the caret outside the chapter"<<editor.sourceSelection();
                return 57;
            }
        }
        const int inside=source.indexOf("leaf body")+4;
        editor.restoreSourceSelection(inside,inside);
        if(!clickFold("Parent")||visible("leaf body")||!clickFold("Parent")||
           editor.sourceSelection()!=qMakePair(inside,inside)){
            qWarning()<<"fold lost the caret inside the chapter"<<editor.sourceSelection();
            return 58;
        }
        editor.restoreSourceSelection(outside+2,outside);
        for(bool folded:{true,false}){
            if(!clickFold("Parent")||visible("leaf body")==folded||
               editor.sourceSelection()!=qMakePair(outside+2,outside))return 59;
        }
        editor.restoreSourceSelection(outside,outside);
        if(!clickFold("Leaf")||visible("leaf body")||visible("Code sample")||!visible("sibling body")||
           !clickFold("Detail")||visible("Sibling")||!visible("next body")||
           !clickFold("Child")||visible("Detail")||
           !clickFold("Parent")||visible("Child")||
           !clickFold("Parent")||!visible("Child")||visible("Detail")||
           !clickFold("Child")||!visible("Detail")||visible("Leaf")||
           !clickFold("Detail")||!visible("Leaf")||visible("leaf body")||
           !clickFold("Leaf")||!visible("leaf body")||!visible("Code sample")){
            qWarning()<<"heading fold hierarchy"<<editor.toPlainText();return 46;
        }
        if(!clickFold("Parent"))return 47;
        const int next=source.indexOf("# Next");
        editor.restoreSourceSelection(next,next);
        QKeyEvent backspace(QEvent::KeyPress,Qt::Key_Backspace,Qt::NoModifier);
        QApplication::sendEvent(&editor,&backspace);
        if(!visible("leaf body")||editor.markdown()!=source)return 48;
        if(!clickFold("Parent"))return 49;
        const int body=source.indexOf("leaf body");
        editor.restoreSourceSelection(body,body);
        if(!visible("leaf body")||editor.sourceSelection()!=qMakePair(body,body))return 50;
        if(!clickFold("Next")||visible("next body"))return 51;
        const int parentTitle=source.indexOf("Parent");
        editor.restoreSourceSelection(parentTitle,parentTitle);
        QKeyEvent type(QEvent::KeyPress,Qt::Key_X,Qt::NoModifier,"X");
        QApplication::sendEvent(&editor,&type);
        QApplication::processEvents();
        QString edited=source;
        edited.insert(parentTitle,'X');
        if(visible("next body")||editor.markdown()!=edited)return 52;
        editor.setSource(edited,true);
        if(!visible("next body"))return 53;
    }
    for(const QString &suffix:{QString(),QString("\n\n# Following\ntext")}){
        const QString before="Opening\n\n## Earlier heading\n- First item\n- Last item\n";
        const QString heading="## Title";
        const int end=before.size()+heading.size();
        for(bool deleteSelection:{false,true}){
            LiveEditor editor;
            editor.resize(640,400);
            editor.show();
            editor.setSource(before+heading+suffix,true);
            editor.restoreSourceSelection(deleteSelection?int(before.size())+2:end,end);
            for(int length=deleteSelection?2:int(heading.size())-1;length>=2;--length){
                QKeyEvent backspace(QEvent::KeyPress,Qt::Key_Backspace,Qt::NoModifier);
                QApplication::sendEvent(&editor,&backspace);
                const auto previous=editor.document()->find("Earlier heading").block();
                const auto item=editor.document()->find("Last item").block();
                const int position=before.size()+length;
                if(editor.markdown()!=before+heading.left(length)+suffix||
                   editor.sourceSelection()!=qMakePair(position,position)||
                   previous.text()!="Earlier heading"||!item.textList()||
                   editor.textCursor().block().text()!=heading.left(length)){
                    qWarning()<<"deleting heading title"<<suffix<<deleteSelection<<length<<editor.toPlainText();
                    return 54;
                }
            }
        }
    }
    for(int level=1;level<=4;++level){
        LiveEditor editor;
        editor.resize(640,360);
        editor.document()->setDocumentMargin(40);
        editor.show();
        const QString text=QString(level,'#')+" Title\nParagraph";
        editor.setSource(text,true);
        const auto title=editor.document()->find("Title").block();
        const QPoint point(19,editor.cursorRect(QTextCursor(title)).center().y());
        const QPoint global=editor.viewport()->mapToGlobal(point);
        const QEvent::Type clicks[]={QEvent::MouseButtonPress,QEvent::MouseButtonDblClick,QEvent::MouseButtonPress};
        for(int i=0;i<3;++i){
            QMouseEvent press(clicks[i],point,global,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(editor.viewport(),&press);
            QMouseEvent release(QEvent::MouseButtonRelease,point,global,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(editor.viewport(),&release);
            if(editor.textCursor().hasSelection()||editor.toPlainText().contains("Paragraph")!=(i==1)||
               editor.toPlainText().contains('#')||editor.markdown()!=text){
                qWarning()<<"rapid heading fold"<<level<<i<<editor.toPlainText()<<editor.textCursor().selectedText();
                return 56;
            }
        }
    }
    for(const QString &body:{QString("[website](https://example.com/) description"),
                             QString("https://example.com/ description"),
                             QString("[website](https://example.com/)")}){
        for(bool extendToDescription:{false,true}){
            if(extendToDescription&&!body.endsWith("description"))continue;
            LiveEditor editor;
            editor.resize(640,360);
            editor.show();
            const QString source="- previous\n- "+body+"\n- next";
            editor.setSource(source,true);
            const auto link=editor.document()->find(body.startsWith('[')?"website":"https://example.com/");
            if(link.isNull())return 60;
            QTextCursor selected=link;
            if(extendToDescription){
                selected.setPosition(link.selectionStart()+2);
                selected.movePosition(QTextCursor::EndOfBlock,QTextCursor::KeepAnchor);
            }
            editor.setTextCursor(selected);
            const auto row=editor.textCursor().block();
            if(!row.textList()||row.text().startsWith('-')||!editor.textCursor().hasSelection()||
               editor.textCursor().selectedText().startsWith("- ")||editor.markdown()!=source){
                qWarning()<<"list marker appeared during link selection"<<body<<editor.toPlainText();
                return 61;
            }
        }
    }
    return 0;
}
