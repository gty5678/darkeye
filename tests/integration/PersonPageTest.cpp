#include "QtTestEntry.h"

#include "ui/pages/PersonPage.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "database/SchemaManager.h"
#include "database/DataChangeSet.h"
#include "database/SqliteConnection.h"
#include "database/repositories/PersonRepository.h"
#include "database/repositories/PrivateRepository.h"
#include "database/repositories/WorkRepository.h"
#include "services/collection/PersonQueryService.h"
#include "services/external/LlmTranslationService.h"
#include "ui/pages/PersonDetailPage.h"
#include "darkeye_ui/components/CompleterLineEdit.h"
#include "darkeye_ui/components/Charts.h"
#include "darkeye_ui/components/CollapsibleSection.h"
#include "darkeye_ui/components/HeartLabel.h"
#include "darkeye_ui/components/IconButton.h"
#include "darkeye_ui/components/LazyScrollArea.h"
#include "darkeye_ui/components/OctImage.h"
#include "ui/components/ImageDropWidget.h"
#include "ui/components/PersonCard.h"
#include "ui/pages/ModifyActorPage.h"
#include "ui/pages/ModifyActressPage.h"
#include "ui/components/PersonInfoPanel.h"
#include "ui/components/ClickableLabel.h"
#include "settings/Settings.h"
#include "ui/components/ActressWorkTimeline.h"
#include "motion/Motion.h"
#include "ui/components/AsyncImageLabel.h"
#include "ui/components/WorkCard.h"
#include "ui/components/WikiTextEdit.h"
#include "ui/layouts/myads/PaneWidget.h"
#include "ui/layouts/myads/ThemeAdapter.h"
#include "ui/layouts/myads/WorkspaceWidget.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QAbstractItemView>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QHelpEvent>
#include <QHeaderView>
#include <QLabel>
#include <QLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUrlQuery>
#include <QJsonObject>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScopeGuard>
#include <QSet>
#include <QSqlQuery>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolTip>
#include <QToolButton>
#include <QWheelEvent>
#include <QtTest>
#include <algorithm>
#include <memory>

namespace {
bool initializePersonDatabases(const QTemporaryDir &directory,
                               darkeye::SqliteConnection &publicConnection,
                               darkeye::SqliteConnection &privateConnection,
                               QString *error)
{
    using namespace darkeye;
    return publicConnection.open(directory.filePath(QStringLiteral("public.db")), false, error)
        && privateConnection.open(directory.filePath(QStringLiteral("private.db")), false, error)
        && SchemaManager::initializeEmptyDatabase(publicConnection, DatabaseKind::Public, error)
        && SchemaManager::initializeEmptyDatabase(privateConnection, DatabaseKind::Private, error);
}
} // namespace

class PersonPageTest final : public QObject
{
    Q_OBJECT

private slots:
    void pageSwitchDoesNotFocusNameFilter_data();
    void pageSwitchDoesNotFocusNameFilter();
    void filtersActressesAndRespectsFavoriteScope();
    void refreshScrollPosition_data();
    void refreshScrollPosition();
    void sortsPeopleByPrivateWorkCount();
    void filterBarsShareGeometry();
    void actressPageSplitsEvenlyInNarrowWorkspace();
    void actressDetailDatesAlign();
    void actressDetailUsesLocalizedName();
    void nameEditorUsesInterfaceLanguageColumns();
    void detailAndEditorCompletePersonRoundTrip();
    void actressCaptureMatchesAliasesByName();
    void editorPersistsAvatarLock_data();
    void editorPersistsAvatarLock();
    void editorDeletesUnlinkedPersonAndAvatar_data();
    void editorDeletesUnlinkedPersonAndAvatar();
    void editorRedirectsNamesWorksAndAvatar_data();
    void editorRedirectsNamesWorksAndAvatar();
    void editorLayoutsPersistSeparately();
    void actorEditorOpensCustomExternalLinks();
    void editorTranslatesNamesForInterfaceLanguage_data();
    void editorTranslatesNamesForInterfaceLanguage();
    void captureExternalUrl(const QUrl &url) { m_externalUrl = url; }
    void actressTimelineSupportsPreviewAndMiddleButtonPan();
    void actressTimelineScrollsWithHiddenBars();
    void actressTimelineClipsThumbnailsAtRuler();
    void actressTimelineFitsAfterLayout();
    void actressTimelineStacksSameDayWorksBelowAxis();
    void actressTimelineZoomKeepsPointerAnchor();
    void actressTimelineFollowsTheme();
    void actressTimelineCanNavigateWorkDates();
    void timelineProgrammaticFitAnimatesAndYieldsToInput();

private:
    QUrl m_externalUrl;
};

void PersonPageTest::actressCaptureMatchesAliasesByName()
{
    using namespace darkeye;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false));
    QVERIFY(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public));
    PersonRepository people(connection.database());
    const auto id = people.create(PersonKind::Actress, QStringLiteral("主译名"), QStringLiteral("現在名"));
    QVERIFY(id);
    auto details = people.findDetails(PersonKind::Actress, *id);
    QVERIFY(details);
    details->names.append({.chinese = QStringLiteral("甲译名"), .japanese = QStringLiteral("旧名甲"),
                           .english = QStringLiteral("Local A"), .traditionalChinese = QStringLiteral("甲譯名")});
    details->names.append({.chinese = QStringLiteral("乙译名"), .japanese = QStringLiteral("旧名乙"),
                           .korean = QStringLiteral("이전 이름")});
    details->names.append({.chinese = QStringLiteral("手填译名"), .japanese = QStringLiteral("手入力名")});
    QVERIFY(people.updateDetails(*details));
    details = people.findDetails(PersonKind::Actress, *id);
    QVERIFY(details);
    QCOMPARE(details->names.size(), 4);

    ThemeService themes(*qApp);
    ModifyActressPage editor(connection.database(), themes, directory.path());
    QVERIFY(editor.loadActress(*id));
    const QJsonObject capture{
        {QStringLiteral("日文名"), QStringLiteral("現在名")},
        {QStringLiteral("alias_chain"), QJsonArray{
             QJsonObject{{QStringLiteral("jp"), QStringLiteral("旧名甲")}},
             QJsonObject{{QStringLiteral("jp"), QStringLiteral("新たな別名")}},
             QJsonObject{{QStringLiteral("jp"), QStringLiteral(" 旧名乙 ")},
                         {QStringLiteral("en"), QStringLiteral("Captured B")}}}}
    };
    QVERIFY(editor.applyCapture(capture));
    QVERIFY(editor.applyCapture(capture));
    QVERIFY(editor.savePerson());

    const auto saved = people.findDetails(PersonKind::Actress, *id);
    QVERIFY(saved);
    QCOMPARE(saved->names.size(), 5);
    QCOMPARE(saved->names.at(0).id, details->names.at(0).id);
    QCOMPARE(saved->names.at(1).id, details->names.at(2).id);
    QCOMPARE(saved->names.at(1).chinese, QStringLiteral("乙译名"));
    QCOMPARE(saved->names.at(1).korean, QStringLiteral("이전 이름"));
    QCOMPARE(saved->names.at(1).english, QStringLiteral("Captured B"));
    QCOMPARE(saved->names.at(2).japanese, QStringLiteral("新たな別名"));
    QVERIFY(saved->names.at(2).chinese.isEmpty());
    QCOMPARE(saved->names.at(3).id, details->names.at(1).id);
    QCOMPARE(saved->names.at(3).chinese, QStringLiteral("甲译名"));
    QCOMPARE(saved->names.at(3).traditionalChinese, QStringLiteral("甲譯名"));
    QCOMPARE(saved->names.at(3).english, QStringLiteral("Local A"));
    QCOMPARE(saved->names.at(4).id, details->names.at(3).id);
    QCOMPARE(saved->names.at(4).chinese, QStringLiteral("手填译名"));
}

void PersonPageTest::editorPersistsAvatarLock_data()
{
    QTest::addColumn<bool>("actress");
    QTest::newRow("actor") << false;
    QTest::newRow("actress") << true;
}

void PersonPageTest::editorPersistsAvatarLock()
{
    QFETCH(bool, actress);
    using namespace darkeye;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection connection;
    QVERIFY(connection.open(directory.filePath(QStringLiteral("public.db")), false));
    QVERIFY(SchemaManager::initializeEmptyDatabase(connection, DatabaseKind::Public));
    PersonRepository people(connection.database());
    const auto kind = actress ? PersonKind::Actress : PersonKind::Actor;
    const auto id = people.create(kind, QStringLiteral("演员"), {});
    QVERIFY(id);

    ThemeService themes(*qApp);
    ModifyActressPage actressEditor(connection.database(), themes, directory.path());
    ModifyActorPage actorEditor(connection.database(), themes, directory.path());
    auto &editor = actress ? static_cast<PersonEditorPage &>(actressEditor) : actorEditor;
    QVERIFY(editor.loadPerson(kind, *id));
    const auto boxes = editor.findChildren<QCheckBox *>();
    const auto avatarLock = std::find_if(boxes.cbegin(), boxes.cend(), [](const QCheckBox *box) {
        return box->property("testId") == QStringLiteral("PersonAvatarLockInput");
    });
    QVERIFY(avatarLock != boxes.cend());
    QVERIFY(!(*avatarLock)->isChecked());
    (*avatarLock)->click();
    QVERIFY(editor.savePerson());
    QVERIFY(!people.allowsCrawledAvatar(kind, *id));
    QVERIFY(editor.loadPerson(kind, *id));
    QVERIFY((*avatarLock)->isChecked());

    const QString source = directory.filePath(QStringLiteral("replacement.png"));
    QImage replacement(8, 8, QImage::Format_RGB32);
    replacement.fill(Qt::blue);
    QVERIFY(replacement.save(source));
    auto *imageDrop = editor.findChild<ImageDropWidget *>(QStringLiteral("PersonImageDropWidget"));
    QVERIFY(imageDrop);
    QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
    imageDrop->setImagePath(source);
    QVERIFY(editor.savePerson());
    const auto details = people.findDetails(kind, *id);
    QVERIFY(details);
    QVERIFY(details->avatarLocked);
    QVERIFY(QFileInfo::exists(directory.filePath(details->imagePath)));
    QCOMPARE(commits.size(), 1);
    QVERIFY(!commits.first()[1].value<DataChangeSet>().fullGraph());

    QSqlQuery sql(connection.database());
    QVERIFY(sql.exec(QStringLiteral("CREATE TRIGGER fail_person BEFORE UPDATE ON %1 "
                                    "BEGIN SELECT RAISE(ABORT,'reject'); END")
                     .arg(actress ? "actress" : "actor")));
    const auto files = QDir(directory.path()).entryList({"*.jpg"}, QDir::Files);
    replacement.fill(Qt::red);
    QVERIFY(replacement.save(source));
    imageDrop->setImagePath(source);
    QVERIFY(!editor.savePerson());
    QCOMPARE(commits.size(), 1);
    QCOMPARE(QDir(directory.path()).entryList({"*.jpg"}, QDir::Files), files);
    QVERIFY(QImage(directory.filePath(details->imagePath)).pixelColor(0, 0).blue() > 240);
    QVERIFY(sql.exec("DROP TRIGGER fail_person"));
    QVERIFY(editor.loadPerson(kind, *id));

    (*avatarLock)->click();
    QVERIFY(editor.savePerson());
    QVERIFY(people.allowsCrawledAvatar(kind, *id));
    QCOMPARE(imageDrop->imagePath(), details->imagePath);
}

void PersonPageTest::editorDeletesUnlinkedPersonAndAvatar_data()
{
    QTest::addColumn<bool>("actress");
    QTest::newRow("actor") << false;
    QTest::newRow("actress") << true;
}

void PersonPageTest::editorDeletesUnlinkedPersonAndAvatar()
{
    QFETCH(bool, actress);
    const auto kind = actress ? darkeye::PersonKind::Actress : darkeye::PersonKind::Actor;
    QTemporaryDir data;
    QVERIFY(data.isValid());
    darkeye::SqliteConnection connection;
    QVERIFY(connection.open(data.filePath(QStringLiteral("public.db")), false));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public));
    darkeye::PersonRepository people(connection.database());
    const auto id = people.create(kind, QStringLiteral("待删除的演员"), {});
    QVERIFY(id);
    auto details = people.findDetails(kind, *id);
    QVERIFY(details);
    const QString avatarName = QStringLiteral("portrait.png");
    const QString avatarPath = data.filePath(avatarName);
    QImage avatar(10, 10, QImage::Format_RGB32);
    avatar.fill(Qt::red);
    QVERIFY(avatar.save(avatarPath));
    details->imagePath = actress ? avatarPath : avatarName;
    QVERIFY(people.updateDetails(*details));

    darkeye::ThemeService themes(*qApp);
    darkeye::ModifyActressPage actressEditor(connection.database(), themes, data.path());
    darkeye::ModifyActorPage actorEditor(connection.database(), themes, data.path());
    auto &editor = actress ? static_cast<darkeye::PersonEditorPage &>(actressEditor) : actorEditor;
    QVERIFY(editor.loadPerson(kind, *id));
    const QString buttonId = actress ? QStringLiteral("ActressDeleteButton")
                                     : QStringLiteral("ActorDeleteButton");
    const auto buttons = editor.findChildren<QPushButton *>();
    const auto remove = std::find_if(buttons.cbegin(), buttons.cend(), [&buttonId](QPushButton *button) {
        return button->property("testId").toString() == buttonId;
    });
    QVERIFY(remove != buttons.cend());
    QSignalSpy deleted(&editor, &darkeye::PersonEditorPage::personDeleted);
    const auto clickRemove = [&](QMessageBox::StandardButton answer) {
        QTimer::singleShot(0, &editor, [&editor, answer] {
            if (auto *dialog = editor.findChild<QMessageBox *>())
                dialog->button(answer)->click();
        });
        (*remove)->click();
    };

    clickRemove(QMessageBox::No);
    QCOMPARE(deleted.count(), 0);
    QVERIFY(people.findDetails(kind, *id));
    QVERIFY(QFileInfo::exists(avatarPath));

    darkeye::WorkRepository works(connection.database());
    darkeye::Work work;
    work.serialNumber = QStringLiteral("LINKED-001");
    const QList<qint64> ids{*id};
    const QList<qint64> noIds;
    const auto workId = works.insertComplete(work, actress ? ids : noIds, actress ? noIds : ids, {});
    QVERIFY(workId);
    clickRemove(QMessageBox::Yes);
    QCOMPARE(deleted.count(), 0);
    QVERIFY(people.findDetails(kind, *id));
    QVERIFY(QFileInfo::exists(avatarPath));
    const auto windows = QApplication::topLevelWidgets();
    QVERIFY(std::any_of(windows.cbegin(), windows.cend(), [](QWidget *window) {
        const auto *label = window->findChild<QLabel *>(QStringLiteral("DesignToastLabel"));
        return label && label->text().contains(QStringLiteral("暂时无法删除"));
    }));

    QVERIFY(works.setDeleted(*workId, true));
    QVERIFY(works.permanentlyRemoveDeletedMany({*workId}));
    clickRemove(QMessageBox::Yes);
    QCOMPARE(deleted.count(), 1);
    QCOMPARE(editor.personId(), 0);
    QVERIFY(!people.findDetails(kind, *id));
    QVERIFY(!QFileInfo::exists(avatarPath));
}

void PersonPageTest::editorRedirectsNamesWorksAndAvatar_data()
{
    QTest::addColumn<bool>("actress");
    QTest::newRow("actor") << false;
    QTest::newRow("actress") << true;
}

void PersonPageTest::editorRedirectsNamesWorksAndAvatar()
{
    QFETCH(bool, actress);
    const auto kind = actress ? darkeye::PersonKind::Actress : darkeye::PersonKind::Actor;
    const QString prefix = actress ? QStringLiteral("Actress") : QStringLiteral("Actor");
    QTemporaryDir data;
    QVERIFY(data.isValid());
    darkeye::SqliteConnection connection;
    QVERIFY(connection.open(data.filePath(QStringLiteral("public.db")), false));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public));
    const QString privatePath = data.filePath(QStringLiteral("private.db"));
    darkeye::SqliteConnection privateConnection;
    QVERIFY(privateConnection.open(privatePath, false));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateConnection, darkeye::DatabaseKind::Private));
    darkeye::PrivateRepository favorites(privateConnection.database());
    darkeye::PersonRepository people(connection.database());
    const auto source = people.create(kind, QStringLiteral("原男优"), {});
    const auto target = people.create(kind, QStringLiteral("保留男优"), {});
    QVERIFY(source && target);
    if (actress)
        QVERIFY(favorites.addFavoriteActress(*source, QStringLiteral("原男优")));
    auto sourceDetails = people.findDetails(kind, *source);
    auto targetDetails = people.findDetails(kind, *target);
    QVERIFY(sourceDetails && targetDetails);
    sourceDetails->names.append({0, QStringLiteral("原别名"), {}, {}, {}, {}, QStringLiteral("별명")});
    targetDetails->names.append({0, QStringLiteral("保留别名"), {}, {}, {}, {}, {}});
    sourceDetails->notes = QStringLiteral("原备注");
    targetDetails->notes = QStringLiteral("保留备注");
    sourceDetails->height = 160;
    targetDetails->height = 180;
    sourceDetails->imagePath = QStringLiteral("source.png");
    targetDetails->imagePath = QStringLiteral("target.png");
    QImage avatar(10, 10, QImage::Format_RGB32);
    avatar.fill(Qt::red);
    QVERIFY(avatar.save(data.filePath(sourceDetails->imagePath)));
    avatar.fill(Qt::blue);
    QVERIFY(avatar.save(data.filePath(targetDetails->imagePath)));
    QVERIFY(people.updateDetails(*sourceDetails));
    QVERIFY(people.updateDetails(*targetDetails));
    darkeye::WorkRepository works(connection.database());
    darkeye::Work work;
    work.serialNumber = QStringLiteral("ACTOR-SOURCE-001");
    const auto insertWork = [&](const QList<qint64> &cast) {
        const QList<qint64> empty;
        return works.insertComplete(work, actress ? cast : empty, actress ? empty : cast, {});
    };
    const auto sourceWork = insertWork({*source});
    work.serialNumber = QStringLiteral("ACTOR-SHARED-001");
    const auto sharedWork = insertWork({*target, *source});
    QVERIFY(sourceWork && sharedWork);

    darkeye::ThemeService themes(*qApp);
    darkeye::ModifyActorPage actorEditor(connection.database(), themes, data.path());
    darkeye::ModifyActorPage retainedActor(connection.database(), themes, data.path());
    darkeye::ModifyActressPage actressEditor(connection.database(), themes, data.path(), nullptr, {}, {}, privatePath);
    darkeye::ModifyActressPage retainedActress(connection.database(), themes, data.path());
    auto &editor = actress ? static_cast<darkeye::PersonEditorPage &>(actressEditor) : actorEditor;
    auto &retainedEditor = actress ? static_cast<darkeye::PersonEditorPage &>(retainedActress) : retainedActor;
    QVERIFY(editor.loadPerson(kind, *source));
    QVERIFY(retainedEditor.loadPerson(kind, *target));
    auto *retainedNotes = retainedEditor.findChild<darkeye::WikiTextEdit *>();
    QVERIFY(retainedNotes);
    retainedNotes->setPlainText(QStringLiteral("保留编辑器中的未提交备注"));
    connect(&editor, &darkeye::PersonEditorPage::personRedirected, &retainedEditor,
            [&retainedEditor](darkeye::PersonKind kind, qint64, qint64 targetId) {
                retainedEditor.refreshRedirectedPerson(kind, targetId);
            });
    const auto buttons = editor.findChildren<QPushButton *>();
    const auto findButton = [&](const QString &id) -> QPushButton * {
        const auto match = std::find_if(buttons.cbegin(), buttons.cend(), [&id](QPushButton *button) {
            return button->property("testId") == id;
        });
        return match == buttons.cend() ? nullptr : *match;
    };
    const auto *cancel = findButton(QStringLiteral("PersonCancelButton"));
    QVERIFY(cancel && cancel->isHidden());
    const auto *remove = qobject_cast<darkeye::IconButton *>(findButton(prefix + QStringLiteral("DeleteButton")));
    QVERIFY(remove);
    QCOMPARE(remove->iconName(), QStringLiteral("trash_2"));
    auto *redirect = qobject_cast<darkeye::IconButton *>(findButton(prefix + QStringLiteral("RedirectButton")));
    QVERIFY(redirect);
    QCOMPARE(redirect->iconName(), QStringLiteral("merge"));
    QSignalSpy redirected(&editor, &darkeye::PersonEditorPage::personRedirected);
    const auto chooseTarget = [&](bool confirm) {
        QTimer::singleShot(0, &editor, [&, confirm] {
            auto *dialog = editor.findChild<QDialog *>(prefix + QStringLiteral("RedirectDialog"));
            QVERIFY(dialog);
            auto rejectOnFailure = qScopeGuard([dialog] { dialog->reject(); });
            auto *picker = dialog->findChild<QComboBox *>(prefix + QStringLiteral("RedirectTarget"));
            auto *actions = dialog->findChild<QDialogButtonBox *>();
            QVERIFY(picker && actions);
            QVERIFY(picker->findData(*source) < 0);
            QVERIFY(!actions->button(QDialogButtonBox::Ok)->isEnabled());
            const int index = picker->findData(*target);
            QVERIFY(index >= 0);
            picker->setCurrentIndex(index);
            QVERIFY(actions->button(QDialogButtonBox::Ok)->isEnabled());
            actions->button(confirm ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
            rejectOnFailure.dismiss();
        });
        redirect->click();
    };
    chooseTarget(false);
    QCOMPARE(redirected.count(), 0);
    QVERIFY(people.findDetails(kind, *source));
    chooseTarget(true);
    QCOMPARE(redirected.count(), 1);
    QCOMPARE(redirected.first(), (QList<QVariant>{QVariant::fromValue(kind), *source, *target}));
    QVERIFY(!people.findDetails(kind, *source));
    const auto merged = people.findDetails(kind, *target);
    QVERIFY(merged);
    QCOMPARE(merged->height, targetDetails->height);
    QCOMPARE(merged->notes, targetDetails->notes);
    QCOMPARE(merged->imagePath, targetDetails->imagePath);
    QCOMPARE(merged->names.size(), 4);
    QCOMPARE(merged->names.at(0).chinese, QStringLiteral("保留男优"));
    QCOMPARE(merged->names.at(1).chinese, QStringLiteral("保留别名"));
    QCOMPARE(merged->names.at(2).chinese, QStringLiteral("原男优"));
    QCOMPARE(merged->names.at(3).korean, QStringLiteral("별명"));
    QCOMPARE(people.findByName(kind, QStringLiteral("原别名")), target);
    for (qint64 workId : {*sourceWork, *sharedWork})
    {
        const auto details = works.findDetailsById(workId);
        QVERIFY(details);
        const auto &cast = actress ? details->actresses : details->actors;
        QCOMPARE(cast.size(), 1);
        QCOMPARE(cast.first().id, *target);
    }
    if (actress)
    {
        QVERIFY(!favorites.isFavoriteActress(*source));
        QVERIFY(favorites.isFavoriteActress(*target));
    }
    QCOMPARE(retainedNotes->toPlainText(), QStringLiteral("保留编辑器中的未提交备注"));
    QVERIFY(retainedEditor.savePerson());
    QCOMPARE(people.findByName(kind, QStringLiteral("原别名")), target);
    QVERIFY(!QFileInfo::exists(data.filePath(sourceDetails->imagePath)));
    QVERIFY(QFileInfo::exists(data.filePath(targetDetails->imagePath)));
}

void PersonPageTest::actorEditorOpensCustomExternalLinks()
{
    QTemporaryDir data;
    QVERIFY(data.isValid());
    darkeye::SqliteConnection connection;
    QVERIFY(connection.open(data.filePath(QStringLiteral("public.db")), false));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public));
    const auto kind = darkeye::PersonKind::Actor;
    const QString privatePath = data.filePath(QStringLiteral("private.db"));
    darkeye::SqliteConnection privateConnection;
    QVERIFY(privateConnection.open(privatePath, false));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateConnection, darkeye::DatabaseKind::Private));
    darkeye::PrivateRepository favorites(privateConnection.database());
    darkeye::PersonRepository people(connection.database());
    const auto id = people.create(kind, QStringLiteral("中文名"), QStringLiteral("日本語の名前"));
    QVERIFY(id);

    QFile config(data.filePath(QStringLiteral("actor_nav_buttons.json")));
    QVERIFY(config.open(QIODevice::WriteOnly));
    const QByteArray customLinks =
        "[{\"name\":\"Custom search\",\"url\":\"https://example.com/?jp={jp_name}&cn={cn_name}\","
        "\"quote\":[\"jp_name\",\"cn_name\"]}]";
    QCOMPARE(config.write(customLinks), customLinks.size());
    const QString configPath = config.fileName();
    config.close();

    darkeye::ThemeService themes(*qApp);
    darkeye::ModifyActorPage editor(connection.database(), themes, data.path(), nullptr, {}, configPath);
    QVERIFY(editor.loadPerson(kind, *id));
    const auto buttons = editor.findChildren<QPushButton *>();
    const auto link = std::find_if(buttons.cbegin(), buttons.cend(), [](const QPushButton *button) {
        return button->property("testId").toString() == QStringLiteral("ActorExternalLinkButton");
    });
    QVERIFY(link != buttons.cend());
    QCOMPARE((*link)->text(), QStringLiteral("Custom search"));

    QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "captureExternalUrl");
    const auto resetHandler = qScopeGuard([] { QDesktopServices::unsetUrlHandler(QStringLiteral("https")); });
    (*link)->click();
    QCOMPARE(m_externalUrl.host(), QStringLiteral("example.com"));
    QCOMPARE(QUrlQuery(m_externalUrl).queryItemValue(QStringLiteral("jp"), QUrl::FullyDecoded),
             QStringLiteral("日本語の名前"));
    QCOMPARE(QUrlQuery(m_externalUrl).queryItemValue(QStringLiteral("cn"), QUrl::FullyDecoded),
             QStringLiteral("中文名"));

    auto *names = editor.findChild<QTableWidget *>();
    QVERIFY(names && names->item(0, 1));
    names->item(0, 1)->setText(QStringLiteral("編集 & 名前"));
    (*link)->click();
    QCOMPARE(QUrlQuery(m_externalUrl).queryItemValue(QStringLiteral("jp"), QUrl::FullyDecoded),
             QStringLiteral("編集 & 名前"));
}

void PersonPageTest::editorTranslatesNamesForInterfaceLanguage_data()
{
    QTest::addColumn<bool>("actress");
    QTest::addColumn<QString>("locale");
    QTest::addColumn<int>("column");
    QTest::addColumn<QString>("expectedTranslation");
    for (const bool actress : {false, true})
    {
        const QByteArray prefix = actress ? "actress-" : "actor-";
        QTest::newRow(prefix + "zh_CN") << actress << QStringLiteral("zh_CN") << 0 << QStringLiteral("测试译名");
        QTest::newRow(prefix + "zh_TW") << actress << QStringLiteral("zh_TW") << 4 << QStringLiteral("測試譯名");
        QTest::newRow(prefix + "ko") << actress << QStringLiteral("ko") << 5 << QStringLiteral("시험 이름");
        QTest::newRow(prefix + "ja") << actress << QStringLiteral("ja") << -1 << QString();
    }
}

void PersonPageTest::editorTranslatesNamesForInterfaceLanguage()
{
    QFETCH(bool, actress);
    QFETCH(QString, locale);
    QFETCH(int, column);
    QFETCH(QString, expectedTranslation);
    QTemporaryDir data;
    QVERIFY(data.isValid());
    const auto previousDirectory = qgetenv("DARKEYE_DATA_DIR");
    const auto previousLocale = qApp->property(darkeye::settings::activeInterfaceLocaleProperty);
    const auto restoreSettings = qScopeGuard([&] {
        if (previousDirectory.isNull()) qunsetenv("DARKEYE_DATA_DIR");
        else qputenv("DARKEYE_DATA_DIR", previousDirectory);
        qApp->setProperty(darkeye::settings::activeInterfaceLocaleProperty, previousLocale);
    });
    QVERIFY(qputenv("DARKEYE_DATA_DIR", QFile::encodeName(data.path())));
    qApp->setProperty(darkeye::settings::activeInterfaceLocaleProperty, locale);

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QTcpSocket::readyRead, socket, [socket, request = QByteArray{}]() mutable {
            request += socket->readAll();
            const auto separator = request.indexOf("\r\n\r\n");
            if (separator < 0)
                return;
            const auto payload = QJsonDocument::fromJson(request.mid(separator + 4));
            if (!payload.isObject())
                return;
            const auto messages = payload.object().value(QStringLiteral("messages")).toArray();
            const QString prompt = messages.at(1).toObject().value(QStringLiteral("content")).toString();
            QString response;
            if (prompt.contains(QStringLiteral("简体中文")))
                response = QStringLiteral("测试译名");
            else if (prompt.contains(QStringLiteral("台湾繁体中文")))
                response = QStringLiteral("測試譯名");
            else if (prompt.contains(QStringLiteral("韩语")))
                response = QStringLiteral("시험 이름");
            const QByteArray body = "{\"choices\":[{\"message\":{\"content\":\"" +
                response.toUtf8() + "\"}}]}";
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\n"
                          "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    darkeye::TranslationSettings translation;
    translation.model = QStringLiteral("test-model");
    translation.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(server.serverPort());
    translation.retries = 0;
    darkeye::settings::saveTranslation(translation, data.filePath(QStringLiteral("settings.ini")));

    darkeye::SqliteConnection connection;
    QVERIFY(connection.open(data.filePath(QStringLiteral("public.db")), false));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public));
    const QString privatePath = data.filePath(QStringLiteral("private.db"));
    darkeye::SqliteConnection privateConnection;
    QVERIFY(privateConnection.open(privatePath, false));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateConnection, darkeye::DatabaseKind::Private));
    darkeye::PrivateRepository favorites(privateConnection.database());
    darkeye::PersonRepository people(connection.database());
    const auto kind = actress ? darkeye::PersonKind::Actress : darkeye::PersonKind::Actor;
    const auto id = people.create(kind, QStringLiteral("已有中文名"), QStringLiteral("メイン"));
    const auto otherId = people.create(kind, QStringLiteral("另一个男优"), QStringLiteral("ほか"));
    QVERIFY(id && otherId);
    auto details = people.findDetails(kind, *id);
    QVERIFY(details);
    const auto field = column == 4 ? &darkeye::PersonName::traditionalChinese
        : column == 5 ? &darkeye::PersonName::korean : &darkeye::PersonName::chinese;
    details->names.first().traditionalChinese = QStringLiteral("已有繁體名");
    details->names.first().korean = QStringLiteral("기존 이름");
    const QString existingName = details->names.first().*field;
    darkeye::PersonName alias;
    alias.japanese = QStringLiteral("べつめい");
    details->names.append(alias);
    QVERIFY(people.updateDetails(*details));

    darkeye::ThemeService themes(*qApp);
    std::unique_ptr<darkeye::PersonEditorPage> editor;
    if (actress)
        editor = std::make_unique<darkeye::ModifyActressPage>(connection.database(), themes, data.path());
    else
        editor = std::make_unique<darkeye::ModifyActorPage>(connection.database(), themes, data.path());
    QVERIFY(editor->loadPerson(kind, *id));
    const QString prefix = actress ? QStringLiteral("Actress") : QStringLiteral("Actor");
    QPushButton *fill = nullptr;
    QPushButton *overwrite = nullptr;
    for (auto *button : editor->findChildren<QPushButton *>())
    {
        if (button->property("testId").toString() == prefix + QStringLiteral("TranslateMissingButton"))
            fill = button;
        if (button->property("testId").toString() == prefix + QStringLiteral("TranslateOverwriteButton"))
            overwrite = button;
    }
    auto *names = editor->findChild<QTableWidget *>();
    auto *translator = editor->findChild<darkeye::LlmTranslationService *>();
    if (column < 0)
    {
        QVERIFY(!fill && !overwrite && !translator);
        return;
    }
    QVERIFY(fill && overwrite && names && translator);
    QVERIFY(!fill->isHidden() && !overwrite->isHidden());
    QCOMPARE(names->rowCount(), 2);
    const QStringList originalNames{
        names->item(0, 0)->text(), names->item(0, 1)->text(),
        names->item(0, 2)->text(), names->item(0, 3)->text(),
        names->item(0, 4)->text(), names->item(0, 5)->text(),
    };
    fill->click();
    QTRY_COMPARE(names->item(1, column)->text(), expectedTranslation);
    QCOMPARE(names->item(0, column)->text(), existingName);
    QVERIFY((people.findDetails(kind, *id)->names.at(1).*field).isEmpty());

    overwrite->click();
    QTRY_COMPARE(names->item(0, column)->text(), expectedTranslation);
    for (int otherColumn = 0; otherColumn < originalNames.size(); ++otherColumn)
        if (otherColumn != column)
            QCOMPARE(names->item(0, otherColumn)->text(), originalNames.at(otherColumn));
    QCOMPARE(people.findDetails(kind, *id)->names.first().*field, existingName);
    QVERIFY(editor->savePerson());
    QCOMPARE(people.findDetails(kind, *id)->names.first().*field, expectedTranslation);

    QSignalSpy finished(translator, &darkeye::LlmTranslationService::translationFinished);
    overwrite->click();
    QVERIFY(editor->loadPerson(kind, *otherId));
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(fill->isEnabled() && overwrite->isEnabled());
    QCOMPARE(names->item(0, column)->text(), people.findDetails(kind, *otherId)->names.first().*field);
}

void PersonPageTest::editorLayoutsPersistSeparately()
{
    using namespace darkeye::myads;
    QTemporaryDir data;
    QVERIFY(data.isValid());
    darkeye::SqliteConnection connection;
    QVERIFY(connection.open(data.filePath(QStringLiteral("public.db")), false));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(connection, darkeye::DatabaseKind::Public));
    darkeye::ThemeService themes(*qApp);
    const QString actorPath = data.filePath(QStringLiteral("actor.json"));
    const QString actressPath = data.filePath(QStringLiteral("actress.json"));
    const QString names = QStringLiteral("names");
    const QString actions = QStringLiteral("actions");
    const QString notes = QStringLiteral("notes");
    const QString links = QStringLiteral("external_links");
    const QString navPath = data.filePath(QStringLiteral("nav.json"));

    QList<int> actorSplitterSizes;
    {
        darkeye::ModifyActorPage editor(connection.database(), themes, data.path());
        editor.enableLayoutPersistence(actorPath);
        editor.resize(1000, 720);
        editor.show();
        QCoreApplication::processEvents();

        auto *workspace = editor.findChild<WorkspaceWidget *>();
        auto *namesPane = workspace->findPaneByContentId(names);
        auto *actionsPane = workspace->findPaneByContentId(actions);
        QVERIFY(workspace->moveContent(namesPane->paneId(), names, actionsPane->paneId(), DropZone::Center));
        QCoreApplication::processEvents();
        QVERIFY(workspace->findPaneByContentId(links));
        auto *splitter = qobject_cast<QSplitter *>(workspace->findPaneByContentId(actions)->parentWidget());
        QVERIFY(splitter);
        splitter->setSizes({350, 450, 200});
        const auto defaultLayout = workspace->layoutTree().toJson();
        QVERIFY(QMetaObject::invokeMethod(splitter, "splitterMoved", Qt::DirectConnection,
                                          Q_ARG(int, 350), Q_ARG(int, 1)));
        QVERIFY(workspace->layoutTree().toJson() != defaultLayout);
        actorSplitterSizes = splitter->sizes();
    }
    QVERIFY(QFileInfo::exists(actorPath));

    darkeye::ModifyActressPage actress(connection.database(), themes, data.path(), nullptr, {}, navPath);
    actress.enableLayoutPersistence(actressPath);
    QVERIFY(!actress.isInitialized());
    actress.initialize();
    auto *actressWorkspace = actress.findChild<WorkspaceWidget *>();
    QVERIFY(actressWorkspace->findPaneByContentId(names) != actressWorkspace->findPaneByContentId(actions));
    auto *linksPane = actressWorkspace->findPaneByContentId(links);
    auto *notesPane = actressWorkspace->findPaneByContentId(notes);
    QVERIFY(linksPane);
    QVERIFY(actressWorkspace->moveContent(linksPane->paneId(), links, notesPane->paneId(), DropZone::Center));
    QTRY_VERIFY(QFileInfo::exists(actressPath));

    darkeye::ModifyActorPage restoredActor(connection.database(), themes, data.path());
    restoredActor.enableLayoutPersistence(actorPath);
    restoredActor.resize(1000, 720);
    restoredActor.show();
    QCoreApplication::processEvents();
    auto *actorWorkspace = restoredActor.findChild<WorkspaceWidget *>();
    QCOMPARE(actorWorkspace->findPaneByContentId(names), actorWorkspace->findPaneByContentId(actions));
    QVERIFY(actorWorkspace->findPaneByContentId(links));
    auto *restoredSplitter = qobject_cast<QSplitter *>(
        actorWorkspace->findPaneByContentId(actions)->parentWidget());
    QVERIFY(restoredSplitter);
    const auto restoredSizes = restoredSplitter->sizes();
    QCOMPARE(restoredSizes.size(), actorSplitterSizes.size());
    for (qsizetype i = 0; i < restoredSizes.size(); ++i)
        QVERIFY(qAbs(restoredSizes.at(i) - actorSplitterSizes.at(i)) <= 2);

    auto *actorLinks = actorWorkspace->findPaneByContentId(links);
    auto *actorNotes = actorWorkspace->findPaneByContentId(notes);
    QVERIFY(actorWorkspace->moveContent(actorLinks->paneId(), links, actorNotes->paneId(), DropZone::Center));
    const QString legacyPath = data.filePath(QStringLiteral("legacy_actor.json"));
    QVERIFY(actorWorkspace->saveLayout(legacyPath, [](const PaneWidget *, const QString &id) {
        return QJsonObject{{QStringLiteral("content_id"), id}};
    }, {}, nullptr));
    QFile legacyFile(legacyPath);
    QVERIFY(legacyFile.open(QIODevice::ReadOnly));
    auto legacyLayout = QJsonDocument::fromJson(legacyFile.readAll()).object();
    legacyFile.close();
    auto legacyContents = legacyLayout.value(QStringLiteral("pane_contents")).toObject();
    legacyContents.insert(actorNotes->paneId(), QJsonArray{QJsonObject{{QStringLiteral("content_id"), notes}}});
    legacyLayout.insert(QStringLiteral("pane_contents"), legacyContents);
    QVERIFY(legacyFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QVERIFY(legacyFile.write(QJsonDocument(legacyLayout).toJson()) > 0);
    legacyFile.close();

    darkeye::ModifyActorPage legacyActor(connection.database(), themes, data.path());
    legacyActor.enableLayoutPersistence(legacyPath);
    legacyActor.initialize();
    auto *legacyWorkspace = legacyActor.findChild<WorkspaceWidget *>();
    QVERIFY(legacyWorkspace->findPaneByContentId(links));
    QCOMPARE(legacyWorkspace->findPaneByContentId(links), legacyWorkspace->findPaneByContentId(notes));
    QCOMPARE(legacyWorkspace->findPaneByContentId(names), legacyWorkspace->findPaneByContentId(actions));

    darkeye::ModifyActressPage restoredActress(connection.database(), themes, data.path(), nullptr, {}, navPath);
    restoredActress.enableLayoutPersistence(actressPath);
    QVERIFY(!restoredActress.isInitialized());
    restoredActress.initialize();
    auto *restoredActressWorkspace = restoredActress.findChild<WorkspaceWidget *>();
    QVERIFY(restoredActressWorkspace->findPaneByContentId(links));
    QCOMPARE(restoredActressWorkspace->findPaneByContentId(links),
             restoredActressWorkspace->findPaneByContentId(notes));

    darkeye::PersonRepository people(connection.database());
    const auto actorId = people.create(darkeye::PersonKind::Actor, QStringLiteral("男演员"), {});
    const auto actressId = people.create(darkeye::PersonKind::Actress, QStringLiteral("女演员"), {});
    QVERIFY(actorId && actressId);
    darkeye::PersonEditorPage sharedEditor(connection.database(), themes, data.path());
    const auto hasField = [&sharedEditor](const QString &id) {
        const auto fields = sharedEditor.findChildren<QComboBox *>();
        return std::any_of(fields.cbegin(), fields.cend(), [&id](const QComboBox *field) {
            return field->property("testId").toString() == id;
        });
    };
    const auto handsome = QStringLiteral("PersonHandsomeInput");
    const auto cup = QStringLiteral("PersonCupInput");
    QVERIFY(sharedEditor.loadPerson(darkeye::PersonKind::Actor, *actorId));
    QVERIFY(hasField(handsome));
    QVERIFY(!hasField(cup));
    QVERIFY(sharedEditor.loadPerson(darkeye::PersonKind::Actress, *actressId));
    QVERIFY(!hasField(handsome));
    QVERIFY(hasField(cup));
    QVERIFY(sharedEditor.loadPerson(darkeye::PersonKind::Actor, *actorId));
    QVERIFY(hasField(handsome));
    QVERIFY(!hasField(cup));
}

void PersonPageTest::actressTimelineFollowsTheme()
{
    darkeye::ThemeService themes(*qApp);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    darkeye::myads::WorkspaceWidget workspace;
    darkeye::myads::bindDarkeyeTheme(&workspace, &themes);
    auto &timeline = *new darkeye::ActressWorkTimeline(&workspace, {}, {}, &themes);
    QVERIFY(workspace.fillPane(workspace.rootPane(), {
        .widget = &timeline, .title = QStringLiteral("Timeline"),
    }));
    workspace.resize(640, 220);
    darkeye::PersonDetails actress;
    actress.works.append({1, QStringLiteral("TEST"), {}, QStringLiteral("2020-05-01")});
    workspace.show();
    QCoreApplication::processEvents();

    auto *canvas = timeline.findChild<QWidget *>(QStringLiteral("ActressWorkTimelineCanvas"));
    QVERIFY(canvas);
    // The timeline canvas exposes the palette tokens it paints the page
    // background and work markers with; assert those instead of sampling.
    for (const auto theme : {darkeye::ThemeId::Light, darkeye::ThemeId::Red, darkeye::ThemeId::Dark}) {
        QVERIFY(themes.setTheme(theme));
        const auto tokens = themes.currentTokens();
        QCOMPARE(canvas->property("timelineBackground").value<QColor>(),
                 QColor(tokens.pageBackground));
        QCOMPARE(canvas->property("timelineMarkerColor").value<QColor>(), QColor(tokens.primary));
        timeline.setWorks({});
        QVERIFY(!canvas->isVisible());
        QVERIFY(timeline.property("myadsUsePageBackground").toBool());
        QVERIFY(timeline.testAttribute(Qt::WA_StyledBackground));

        timeline.setActress(actress);
        QVERIFY(canvas->isVisible());
        QCOMPARE(canvas->property("timelineBackground").value<QColor>(),
                 QColor(tokens.pageBackground));
        QCOMPARE(canvas->property("timelineMarkerColor").value<QColor>(), QColor(tokens.primary));
        QCOMPARE(timeline.markerCount(), 1);
        const QPoint marker = timeline.markerCenter(1);
        QVERIFY(canvas->rect().contains(marker));
    }
    QVERIFY(themes.setTheme(darkeye::ThemeId::Dark, QStringLiteral("#ab1234")));
    QCOMPARE(themes.customPrimary(), QStringLiteral("#ab1234"));
    QCOMPARE(canvas->property("timelineMarkerColor").value<QColor>(),
             QColor(themes.currentTokens().primary));
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
}

void PersonPageTest::actressPageSplitsEvenlyInNarrowWorkspace()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection publicConnection;
    darkeye::SqliteConnection privateConnection;
    QString errorMessage;
    QVERIFY2(initializePersonDatabases(temporaryDirectory, publicConnection, privateConnection,
                                       &errorMessage), qPrintable(errorMessage));

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    darkeye::ThemeService themes(*application);
    darkeye::myads::WorkspaceWidget workspace;
    workspace.resize(760, 420);
    auto *page = new darkeye::PersonPage(
        darkeye::PersonKind::Actress, publicConnection.database(),
        privateConnection.database(), themes);
    QVERIFY(workspace.fillPane(workspace.rootPane(), {
        .contentId = QStringLiteral("actress"),
        .widget = page,
        .title = QStringLiteral("女演员"),
    }));
    workspace.show();
    QCoreApplication::processEvents();
    page->initialize();
    QVERIFY(page->isInitialized());

    auto *other = workspace.split(workspace.rootPane(), darkeye::myads::Placement::Right);
    QVERIFY(other);
    QVERIFY(workspace.fillPane(other, {
        .contentId = QStringLiteral("other"),
        .widget = new QLabel(QStringLiteral("B")),
        .title = QStringLiteral("其他"),
    }));
    QSplitter *splitter = nullptr;
    for (auto *candidate : workspace.findChildren<QSplitter *>(QStringLiteral("MyAdsSplitter")))
        if (candidate->isAncestorOf(page)) splitter = candidate;
    QVERIFY(splitter);
    QCOMPARE(splitter->count(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(
        splitter->sizes().size() == 2 &&
        qAbs(splitter->sizes().at(0) - splitter->sizes().at(1)) <= 8,
        2000);

    // The narrow pane scrolls the filter toolbar horizontally instead of
    // clipping it or forcing the pane wider than its sibling.
    auto *bar = page->findChild<QWidget *>(QStringLiteral("PersonFilterBar"));
    auto *filterScroll = page->findChild<QScrollArea *>(QStringLiteral("PersonFilterScrollArea"));
    QVERIFY(bar && filterScroll);
    QTRY_VERIFY(filterScroll->horizontalScrollBar()->isVisible());
    QTRY_VERIFY(filterScroll->viewport()->height() >= bar->sizeHint().height());
    QCOMPARE(bar->height(), bar->sizeHint().height());
}

void PersonPageTest::filterBarsShareGeometry()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection publicConnection;
    darkeye::SqliteConnection privateConnection;
    QString errorMessage;
    QVERIFY2(initializePersonDatabases(temporaryDirectory, publicConnection, privateConnection,
                                       &errorMessage), qPrintable(errorMessage));

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    darkeye::ThemeService themes(*application);
    darkeye::PersonRepository people(publicConnection.database());
    for (auto kind : {darkeye::PersonKind::Actress, darkeye::PersonKind::Actor}) {
        QVERIFY(people.create(kind, QStringLiteral("A"), {}));
        for (int index = 1; index < 8; ++index)
            QVERIFY(people.create(kind, QStringLiteral("演员姓名 %1").arg(index), {}));
    }
    const QString portraitPath = temporaryDirectory.filePath(QStringLiteral("portrait.png"));
    QImage portrait(100, 240, QImage::Format_RGB32);
    portrait.fill(Qt::blue);
    QVERIFY(portrait.save(portraitPath));
    for (const auto theme : {darkeye::ThemeId::Light, darkeye::ThemeId::Dark}) {
        QVERIFY(themes.setTheme(theme));
        darkeye::PersonPage actress(darkeye::PersonKind::Actress,
            publicConnection.database(), privateConnection.database(), themes);
        darkeye::PersonPage actor(darkeye::PersonKind::Actor,
            publicConnection.database(), privateConnection.database(), themes);
        for (auto *page : {&actress, &actor}) {
            page->initialize();
            page->resize(1200, 600);
            page->show();
        }
        QApplication::processEvents();
        const auto rect = [](QWidget *control, QWidget *page) {
            return QRect(control->mapTo(page, QPoint()), control->size());
        };
        auto *femaleInput = actress.findChild<darkeye::CompleterLineEdit *>();
        auto *maleInput = actor.findChild<darkeye::CompleterLineEdit *>();
        QVERIFY(femaleInput && maleInput);
        QCOMPARE(rect(femaleInput, &actress), rect(maleInput, &actor));
        int cardHeight = 0;
        for (auto *page : {&actress, &actor}) {
            auto *bar = page->findChild<QWidget *>(QStringLiteral("PersonFilterBar"));
            QVERIFY(bar);
            QCOMPARE(bar->y(), 0);
            QCOMPARE(bar->height(), 28);
            auto *input = page->findChild<darkeye::CompleterLineEdit *>();
            const auto inputRect = rect(input, bar);
            QCOMPARE(inputRect.top(), 0);
            QCOMPARE(bar->height() - inputRect.y() - inputRect.height(), 2);
            QCOMPARE(input->height(), input->sizeHint().height());
            for (auto *combo : page->findChildren<QComboBox *>()) {
                if (combo->isHidden()) continue;
                const auto comboRect = rect(combo, bar);
                QCOMPARE(comboRect.top(), 0);
                QCOMPARE(bar->height() - comboRect.y() - comboRect.height(), 2);
                QCOMPARE(combo->height(), combo->sizeHint().height());
            }
            auto *area = page->findChild<QScrollArea *>(QStringLiteral("DesignLazyScrollArea"));
            QVERIFY(area);
            QCOMPARE(rect(area->viewport(), page).top(), bar->geometry().bottom() + 1);
            auto *avatar = page->findChild<darkeye::OctImage *>(QStringLiteral("PersonCardAvatar"));
            QVERIFY(avatar);
            QCOMPARE(rect(avatar, area->viewport()).top(), 0);
            QVERIFY(avatar->containsAvatarPoint(QPointF(avatar->width() / 2.0, 0.5)));

            const auto cards = area->findChildren<darkeye::PersonCard *>();
            QCOMPARE(cards.size(), 8);
            auto *firstCard = cards.first();
            firstCard->updateData(firstCard->personId(), firstCard->name(), portraitPath);
            QTRY_VERIFY(!firstCard->avatar()->pixmap().isNull());
            if (cardHeight == 0) cardHeight = firstCard->height();
            const int columns = (area->viewport()->width() + 4) / (firstCard->width() + 4);
            QVERIFY(columns > 1 && columns < cards.size());
            for (qsizetype index = 0; index < cards.size(); ++index) {
                const auto *card = cards.at(index);
                QCOMPARE(card->minimumHeight(), cardHeight);
                QCOMPARE(card->maximumHeight(), cardHeight);
                QCOMPARE(card->height(), cardHeight);
                QCOMPARE(card->pos() - firstCard->pos(),
                         QPoint(int(index % columns) * (firstCard->width() + 4),
                                int(index / columns) * (cardHeight + 6)));
            }

            const auto preview = qEnvironmentVariable("DARKEYE_PERSON_BAR_PREVIEW");
            if (!preview.isEmpty()) {
                const auto name = page->kind() == darkeye::PersonKind::Actress ? "actress" : "actor";
                const auto mode = theme == darkeye::ThemeId::Light ? "light" : "dark";
                QVERIFY(bar->grab().save(preview + '/' + name + '-' + mode + ".png"));
            }
        }
        const auto femaleCombos = actress.findChildren<QComboBox *>();
        const auto maleCombos = actor.findChildren<QComboBox *>();
        QCOMPARE(femaleCombos.size(), 3);
        QCOMPARE(maleCombos.size(), 1);
        QCOMPARE(rect(femaleCombos.last(), &actress), rect(maleCombos.first(), &actor));
        for (const auto *combo : femaleCombos)
            QVERIFY(combo->height() >= combo->minimumSizeHint().height());
        auto *femaleArea = actress.findChild<QScrollArea *>(QStringLiteral("DesignLazyScrollArea"));
        auto *maleArea = actor.findChild<QScrollArea *>(QStringLiteral("DesignLazyScrollArea"));
        QVERIFY(femaleArea && maleArea);
        QCOMPARE(rect(femaleArea, &actress), rect(maleArea, &actor));
    }
}

void PersonPageTest::pageSwitchDoesNotFocusNameFilter_data()
{
    QTest::addColumn<bool>("actress");
    QTest::newRow("actress") << true;
    QTest::newRow("actor") << false;
}

void PersonPageTest::pageSwitchDoesNotFocusNameFilter()
{
    QFETCH(bool, actress);
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection publicConnection;
    darkeye::SqliteConnection privateConnection;
    QString errorMessage;
    QVERIFY2(initializePersonDatabases(temporaryDirectory, publicConnection, privateConnection,
                                       &errorMessage), qPrintable(errorMessage));

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    darkeye::ThemeService themes(*application);
    darkeye::myads::PaneWidget pane(QStringLiteral("people"));
    auto *otherPage = new QLineEdit;
    QVERIFY(pane.addContent(QStringLiteral("other"), QStringLiteral("Other"), otherPage));
    auto *page = new darkeye::PersonPage(
        actress ? darkeye::PersonKind::Actress : darkeye::PersonKind::Actor,
        publicConnection.database(), privateConnection.database(), themes);
    QVERIFY(pane.addContent(QStringLiteral("people"), QStringLiteral("People"), page));
    QVERIFY(pane.setCurrentContentId(QStringLiteral("other")));
    pane.resize(800, 500);
    pane.show();
    pane.activateWindow();
    otherPage->setFocus();
    QVERIFY(pane.setCurrentContentId(QStringLiteral("people")));
    QApplication::processEvents();
    auto *name = page->findChild<darkeye::CompleterLineEdit *>();
    QVERIFY(name != nullptr);
    QVERIFY(!name->hasFocus());
    QVERIFY(!name->completer()->popup()->isVisible());

    for (int i = 0; i < 3; ++i)
    {
        QVERIFY(pane.setCurrentContentId(QStringLiteral("other")));
        otherPage->setFocus();
        QVERIFY(pane.setCurrentContentId(QStringLiteral("people")));
        QApplication::processEvents();
        QVERIFY(!name->hasFocus());
        QVERIFY(!name->completer()->popup()->isVisible());
    }

    QTest::mouseClick(name, Qt::LeftButton);
    QTRY_VERIFY(name->hasFocus());
    QTest::keyClicks(name, "test");
    QCOMPARE(name->text(), QStringLiteral("test"));
    name->completer()->popup()->hide();
    QVERIFY(pane.setCurrentContentId(QStringLiteral("other")));
    otherPage->setFocus();
    QVERIFY(pane.setCurrentContentId(QStringLiteral("people")));
    QApplication::processEvents();
    QVERIFY(!name->hasFocus());
    QVERIFY(!name->completer()->popup()->isVisible());
    QCOMPARE(name->text(), QStringLiteral("test"));
}

void PersonPageTest::actressTimelineSupportsPreviewAndMiddleButtonPan()
{
    darkeye::ActressWorkTimeline timeline;
    timeline.resize(760, 180);
    darkeye::PersonWorkSummary work;
    work.id = 42;
    work.serialNumber = QStringLiteral("TIMELINE-042");
    work.title = QStringLiteral("时间线悬浮作品");
    work.releaseDate = QStringLiteral("2020-06-18");
    work.highlightTagId = 2;
    work.standard = true;
    timeline.setWorks({work});
    timeline.show();
    QApplication::processEvents();

    auto *canvas = timeline.findChild<QWidget *>(QStringLiteral("ActressWorkTimelineCanvas"));
    auto *scroll = timeline.findChild<QScrollArea *>();
    QVERIFY(canvas != nullptr);
    QVERIFY(scroll != nullptr);
    QTRY_VERIFY(scroll->horizontalScrollBar()->value() > 0);
    const QPoint marker = timeline.markerCenter(work.id);
    QVERIFY(!marker.isNull());
    QMouseEvent hover(QEvent::MouseMove, marker, canvas->mapToGlobal(marker),
                      Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(canvas, &hover);
    QTRY_VERIFY(timeline.hoverPreviewVisible());

    // A delayed Qt tooltip request must keep the standard card, without adding
    // a second plain-text popup over its serial number, cover and title.
    QHelpEvent help(QEvent::ToolTip, marker, canvas->mapToGlobal(marker));
    QApplication::sendEvent(canvas, &help);
    QVERIFY(timeline.hoverPreviewVisible());
    QVERIFY(!QToolTip::isVisible());
    darkeye::WorkCard *preview = nullptr;
    int visiblePreviews = 0;
    for (QWidget *window : QApplication::topLevelWidgets()) {
        auto *card = window->findChild<darkeye::WorkCard *>();
        if (card && card->isVisible() && card->workId() == work.id) {
            preview = card;
            ++visiblePreviews;
        }
    }
    QCOMPARE(visiblePreviews, 1);
    QVERIFY(preview);
    auto *popup = preview->window();
    // The hover preview is a transparent popup hosting one chamfered WorkCard
    // coloured by the work's highlight tag.
    QVERIFY(popup->testAttribute(Qt::WA_TranslucentBackground));
    QCOMPARE(popup->windowFlags().testFlag(Qt::ToolTip), true);
    QCOMPARE(preview->property("cardBackground").value<QColor>(),
             QColor(QStringLiteral("#FFA475")));
    QCOMPARE(preview->objectName(), QStringLiteral("WorkCard"));
    QVERIFY(popup->layout() != nullptr);
    QCOMPARE(popup->layout()->count(), 1);
    auto *serial = preview->findChild<QLabel *>(QStringLiteral("WorkCardSerialNumber"));
    QVERIFY(serial);
    QCOMPARE(serial->text(), work.serialNumber);
    QVERIFY(preview->findChild<darkeye::AsyncImageLabel *>(QStringLiteral("WorkCardCover")));
    bool titleVisible = false;
    for (auto *label : preview->findChildren<QLabel *>()) {
        if (label->text() == work.title && label->isVisible()) titleVisible = true;
    }
    QVERIFY(titleVisible);

    // The old rectangular hit area included this point outside the diamond.
    const QPoint outsideDiamond = marker + QPoint(5, 5);
    QMouseEvent moveOutside(QEvent::MouseMove, outsideDiamond, canvas->mapToGlobal(outsideDiamond),
                            Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(canvas, &moveOutside);
    QVERIFY(!timeline.hoverPreviewVisible());
    QApplication::sendEvent(canvas, &help);
    QVERIFY(!timeline.hoverPreviewVisible());

    QApplication::sendEvent(canvas, &hover);
    QVERIFY(timeline.hoverPreviewVisible());
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(canvas, &leave);
    QVERIFY(!timeline.hoverPreviewVisible());

    QApplication::sendEvent(canvas, &hover);
    QVERIFY(timeline.hoverPreviewVisible());
    const int before = scroll->horizontalScrollBar()->value();
    const QPoint dragStart(qBound(20, marker.x(), canvas->width() - 20), marker.y());
    QTest::mousePress(canvas, Qt::MiddleButton, Qt::NoModifier, dragStart);
    QTest::mouseMove(canvas, dragStart - QPoint(50, 0), 20);
    QTest::mouseRelease(canvas, Qt::MiddleButton, Qt::NoModifier,
                        dragStart - QPoint(50, 0));
    QVERIFY(scroll->horizontalScrollBar()->value() > before);
    QVERIFY(!timeline.hoverPreviewVisible());
}

void PersonPageTest::actressTimelineScrollsWithHiddenBars()
{
    darkeye::ActressWorkTimeline timeline;
    timeline.resize(760, 130);
    QList<darkeye::PersonWorkSummary> works;
    for (int id = 1; id <= 12; ++id) {
        darkeye::PersonWorkSummary work;
        work.id = id;
        work.releaseDate = QStringLiteral("2020-06-18");
        works.append(work);
    }
    timeline.setWorks(works);
    timeline.show();

    auto *scroll = timeline.findChild<QScrollArea *>();
    QVERIFY(scroll);
    auto *horizontal = scroll->horizontalScrollBar();
    auto *vertical = scroll->verticalScrollBar();
    QTRY_VERIFY(horizontal->value() > 0);
    QVERIFY(vertical->maximum() > 0);
    QVERIFY(!horizontal->isVisible());
    QVERIFY(!vertical->isVisible());

    auto *canvas = scroll->widget();
    const QPoint position = canvas->mapFromGlobal(scroll->viewport()->mapToGlobal(QPoint(20, 20)));
    const auto scrollWheel = [canvas, position](Qt::KeyboardModifier modifier) {
        QWheelEvent event(position, canvas->mapToGlobal(position), QPoint(), QPoint(0, -120),
                          Qt::NoButton, modifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(canvas, &event);
    };
    const int initialX = horizontal->value();
    const int initialVertical = vertical->value();
    const int initialCanvasY = canvas->y();
    const double initialScale = timeline.pixelsPerDay();
    scrollWheel(Qt::ControlModifier);
    QVERIFY(horizontal->value() > initialX);
    QCOMPARE(vertical->value(), initialVertical);
    QCOMPARE(canvas->y(), initialCanvasY);
    QCOMPARE(timeline.pixelsPerDay(), initialScale);
    const int scrolledX = horizontal->value();
    scrollWheel(Qt::ShiftModifier);
    QVERIFY(vertical->value() > 0);
    QVERIFY(canvas->y() < initialCanvasY);
    QCOMPARE(initialCanvasY - canvas->y(), vertical->value());
    QCOMPARE(horizontal->value(), scrolledX);
    QCOMPARE(timeline.pixelsPerDay(), initialScale); // vertical scrolling leaves zoom untouched
    vertical->setValue(0);
    QCOMPARE(canvas->y(), initialCanvasY);

    const double scale = timeline.pixelsPerDay();
    QWheelEvent touchpadScroll(position, canvas->mapToGlobal(position), QPoint(0, -25), QPoint(0, -50),
                               Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
    QApplication::sendEvent(canvas, &touchpadScroll);
    QCOMPARE(vertical->value(), 25);
    QCOMPARE(timeline.pixelsPerDay(), scale);
}

void PersonPageTest::actressTimelineClipsThumbnailsAtRuler()
{
    darkeye::ActressWorkTimeline timeline;
    timeline.resize(760, 130);
    darkeye::PersonWorkSummary firstWork;
    firstWork.id = 1;
    firstWork.releaseDate = QStringLiteral("2019-01-01");
    darkeye::PersonDetails first;
    first.works.append(firstWork);
    for (int id = 2; id <= 12; ++id) {
        auto work = firstWork;
        work.id = id;
        work.releaseDate = QStringLiteral("2020-06-18");
        first.works.append(work);
    }
    auto secondWork = firstWork;
    secondWork.id = 13;
    darkeye::PersonDetails second;
    second.works.append(secondWork);
    timeline.setActresses({first, second});
    timeline.show();

    auto *scroll = timeline.findChild<QScrollArea *>();
    QVERIFY(scroll);
    const auto thumbnails = timeline.findChildren<darkeye::OctImage *>(
        QStringLiteral("TimelineActressThumbnail"));
    QCOMPARE(thumbnails.size(), 2);
    auto *firstThumbnail = thumbnails.at(0);
    auto *secondThumbnail = thumbnails.at(1);
    QTRY_VERIFY(scroll->horizontalScrollBar()->value() > 0);
    const auto thumbnailTop = [&](const QWidget *thumbnail) {
        return thumbnail->mapTo(&timeline, QPoint(0, 0)).y();
    };
    const auto verifyAligned = [&](const QWidget *thumbnail, qint64 workId) {
        const int markerY = scroll->widget()->mapTo(&timeline, timeline.markerCenter(workId)).y();
        QCOMPARE(thumbnailTop(thumbnail) + thumbnail->height() / 2, markerY);
    };

    QCOMPARE(firstThumbnail->visibleRegion().boundingRect(), firstThumbnail->rect());
    verifyAligned(firstThumbnail, firstWork.id);
    const int initialTop = thumbnailTop(firstThumbnail);
    auto *vertical = scroll->verticalScrollBar();
    const int partialOffset = firstThumbnail->height() / 2;
    QVERIFY(vertical->maximum() > partialOffset);
    vertical->setValue(partialOffset);
    QCOMPARE(thumbnailTop(firstThumbnail), initialTop - partialOffset);
    QCOMPARE(firstThumbnail->visibleRegion().boundingRect(), firstThumbnail->rect().adjusted(0, partialOffset, 0, 0));

    vertical->setValue(vertical->maximum());
    QVERIFY(firstThumbnail->visibleRegion().isEmpty());
    QCOMPARE(secondThumbnail->visibleRegion().boundingRect(), secondThumbnail->rect());
    verifyAligned(secondThumbnail, secondWork.id);

    vertical->setValue(0);
    QCOMPARE(firstThumbnail->visibleRegion().boundingRect(), firstThumbnail->rect());
}

void PersonPageTest::actressTimelineFitsAfterLayout()
{
    darkeye::ActressWorkTimeline timeline;
    darkeye::PersonWorkSummary start;
    start.id = 1;
    start.releaseDate = QStringLiteral("2016-01-01");
    auto end = start;
    end.id = 2;
    end.releaseDate = QStringLiteral("2026-12-31");
    timeline.setWorks({start, end});
    timeline.show();
    // Workspace layouts can assign the final width after the first show event.
    timeline.resize(1080, 180);
    auto *scroll = timeline.findChild<QScrollArea *>();
    QVERIFY(scroll);
    const auto visibleX = [&](qint64 id) {
        return timeline.markerCenter(id).x() - scroll->horizontalScrollBar()->value();
    };
    QTRY_VERIFY(qAbs(visibleX(start.id) - 32) <= 2);
    QTRY_VERIFY(qAbs(visibleX(end.id) - (scroll->viewport()->width() - 32)) <= 3);
    timeline.hide();
    timeline.resize(760, 180);
    timeline.setWorks({start, end});
    timeline.show();
    QTRY_VERIFY(qAbs(visibleX(start.id) - 32) <= 2);
    QTRY_VERIFY(qAbs(visibleX(end.id) - (scroll->viewport()->width() - 32)) <= 3);
}

void PersonPageTest::actressTimelineStacksSameDayWorksBelowAxis()
{
    darkeye::ActressWorkTimeline timeline;
    timeline.resize(760, 220);
    darkeye::PersonWorkSummary single, first, second, nearby;
    single.id = 1;
    single.releaseDate = QStringLiteral("2019-01-01");
    first.id = 2;
    first.releaseDate = QStringLiteral("2020-06-18");
    second.id = 3;
    second.releaseDate = QStringLiteral("2020-06-18T21:00:00");
    nearby.id = 4;
    nearby.releaseDate = QStringLiteral("2020-06-19");
    timeline.setWorks({single, first, second, nearby});
    timeline.show();

    auto *canvas = timeline.findChild<QWidget *>(QStringLiteral("ActressWorkTimelineCanvas"));
    auto *scroll = timeline.findChild<QScrollArea *>();
    QVERIFY(canvas && scroll);
    QTRY_VERIFY(scroll->horizontalScrollBar()->value() > 0);
    const QPoint firstMark = timeline.markerCenter(first.id);
    const QPoint secondMark = timeline.markerCenter(second.id);
    QCOMPARE(firstMark.x(), secondMark.x());
    QVERIFY(firstMark.y() > timeline.markerCenter(single.id).y());
    QVERIFY(secondMark.y() > firstMark.y());
    QVERIFY(timeline.markerCenter(nearby.id) != firstMark);
    QVERIFY(timeline.markerCenter(nearby.id) != secondMark);

    QSignalSpy clicked(&timeline, &darkeye::ActressWorkTimeline::workRequested);
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, firstMark);
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, secondMark);
    QCOMPARE(clicked.size(), 2);
    QCOMPARE(clicked.at(0).at(0).toLongLong(), first.id);
    QCOMPARE(clicked.at(1).at(0).toLongLong(), second.id);
}

void PersonPageTest::actressTimelineCanNavigateWorkDates()
{
    darkeye::ActressWorkTimeline timeline;
    timeline.resize(760, 210);
    darkeye::PersonWorkSummary early;
    early.id = 1;
    early.releaseDate = QStringLiteral("1985-03-04");
    auto recent = early;
    recent.id = 2;
    recent.releaseDate = QStringLiteral("2020-06-18");
    auto unknown = early;
    unknown.id = 3;
    unknown.releaseDate.clear();
    timeline.setWorks({early, recent, unknown});
    timeline.show();

    auto *scroll = timeline.findChild<QScrollArea *>();
    QVERIFY(scroll);
    QVERIFY(!timeline.findChild<QPushButton *>(QStringLiteral("TimelineUnknownDates")));
    QCOMPARE(timeline.markerCount(), 2);
    QVERIFY(timeline.markerCenter(unknown.id).isNull());
    QVERIFY(!timeline.findChild<QPushButton *>(QStringLiteral("TimelineFitWorks")));
    QVERIFY(!timeline.findChild<QPushButton *>(QStringLiteral("TimelineDateRange")));
    const auto visible = [&](qint64 id) {
        return scroll->viewport()->rect().contains(scroll->widget()->mapTo(
            scroll->viewport(), timeline.markerCenter(id)));
    };
    QTRY_VERIFY(visible(early.id) && visible(recent.id));
    const double initialScale = timeline.pixelsPerDay();

    early.releaseDate = QStringLiteral("1980-03-04");
    timeline.setWorks({early, recent, unknown});
    QTRY_VERIFY(timeline.pixelsPerDay() < initialScale);
    QTRY_VERIFY_WITH_TIMEOUT(visible(early.id) && visible(recent.id), 1500);
    const double scale = timeline.pixelsPerDay();

    auto *canvas = scroll->widget();
    const QPoint cursor = timeline.markerCenter(recent.id);
    QWheelEvent pan(cursor, canvas->mapToGlobal(cursor), QPoint(-45, 0), QPoint(-120, 0),
                    Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
    const int beforePan = scroll->horizontalScrollBar()->value();
    QApplication::sendEvent(canvas, &pan);
    QCOMPARE(scroll->horizontalScrollBar()->value(), beforePan + 45);
    QCOMPARE(timeline.pixelsPerDay(), scale);

    const QPoint blank = canvas->mapFrom(scroll->viewport(), QPoint(120, 100));
    QSignalSpy clicked(&timeline, &darkeye::ActressWorkTimeline::workRequested);
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, blank);
    QTest::mouseMove(canvas, blank - QPoint(30, 0));
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, blank - QPoint(30, 0));
    QVERIFY(scroll->horizontalScrollBar()->value() > beforePan + 45);
    QVERIFY(clicked.isEmpty());

    timeline.setWorks({unknown});
    QCOMPARE(timeline.markerCount(), 0);
    QVERIFY(timeline.works().isEmpty());
    QVERIFY(!scroll->isVisible());
}

void PersonPageTest::timelineProgrammaticFitAnimatesAndYieldsToInput()
{
    using namespace darkeye::motion;
    Motion::setLevel(MotionLevel::Full);
    const auto restore = qScopeGuard([] { Motion::setLevel(MotionLevel::Full); });
    darkeye::ActressWorkTimeline timeline;
    timeline.resize(760, 180);
    darkeye::PersonWorkSummary first;
    first.id = 1;
    first.releaseDate = QStringLiteral("2010-01-01");
    auto last = first;
    last.id = 2;
    last.releaseDate = QStringLiteral("2030-12-31");
    timeline.setWorks({first, last});
    timeline.show();
    QVERIFY(QTest::qWaitForWindowExposed(&timeline));
    auto *scroll = timeline.findChild<QScrollArea *>();
    QVERIFY(scroll);
    auto *horizontal = scroll->horizontalScrollBar();
    auto *canvas = scroll->widget();
    QTRY_VERIFY(horizontal->value() > 0);
    QTRY_VERIFY(!timeline.isProgrammaticScrollAnimating());
    QCOMPARE(timeline.programmaticScrollDurationMs(), 200);

    // A new programmatic fit moves the visible range over ~200ms.
    auto earlier = first;
    earlier.id = 3;
    earlier.releaseDate = QStringLiteral("2005-01-01");
    auto later = last;
    later.id = 4;
    later.releaseDate = QStringLiteral("2035-12-31");
    timeline.setWorks({earlier, later});
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(timeline.isProgrammaticScrollAnimating(), 1000);
    QCOMPARE(timeline.programmaticScrollDurationMs(), 200);
    const int beforeWheel = horizontal->value();
    const int wheelDelta = beforeWheel >= horizontal->maximum() ? 45 : -45;
    const QPoint cursor(canvas->width() / 2, 100);
    QWheelEvent wheel(cursor, canvas->mapToGlobal(cursor), QPoint(wheelDelta, 0),
                      QPoint(wheelDelta, 0), Qt::NoButton, Qt::NoModifier,
                      Qt::ScrollUpdate, false);
    QApplication::sendEvent(canvas, &wheel);
    QVERIFY(!timeline.isProgrammaticScrollAnimating());
    const int wheeled = horizontal->value();
    QVERIFY(wheeled != beforeWheel);
    QTest::qWait(100);
    QVERIFY(!timeline.isProgrammaticScrollAnimating());
    QVERIFY(horizontal->value() != beforeWheel);

    // Dragging the canvas also interrupts an in-flight programmatic fit.
    timeline.setWorks({first, last});
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(timeline.isProgrammaticScrollAnimating(), 1000);
    const int beforeDrag = horizontal->value();
    const QPoint dragStart(140, 100);
    QTest::mousePress(canvas, Qt::MiddleButton, Qt::NoModifier, dragStart);
    QTest::mouseMove(canvas, dragStart - QPoint(50, 0), 10);
    QTest::mouseRelease(canvas, Qt::MiddleButton, Qt::NoModifier, dragStart - QPoint(50, 0));
    QVERIFY(!timeline.isProgrammaticScrollAnimating());
    QVERIFY(horizontal->value() > beforeDrag);

    // Empty results cancel motion and hide the scroll area.
    timeline.setWorks({});
    QVERIFY(!timeline.isProgrammaticScrollAnimating());
    QCOMPARE(timeline.markerCount(), 0);
    QVERIFY(!scroll->isVisible());

    // Motion off commits the final range immediately with zero duration.
    Motion::setLevel(MotionLevel::Off);
    timeline.setWorks({first, last});
    QCoreApplication::processEvents();
    QVERIFY(!timeline.isProgrammaticScrollAnimating());
    QCOMPARE(timeline.programmaticScrollDurationMs(), 0);
    QVERIFY(horizontal->value() > 0);

    // Runtime Full -> Reduced cancels an in-flight programmatic fit to the
    // final range immediately; no stale tween resumes afterwards.
    Motion::setLevel(MotionLevel::Full);
    timeline.setWorks({earlier, later});
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(timeline.isProgrammaticScrollAnimating(), 1000);
    Motion::setLevel(MotionLevel::Reduced);
    QVERIFY(!timeline.isProgrammaticScrollAnimating());
    QTest::qWait(80);
    const int settledValue = horizontal->value();
    QVERIFY(settledValue > 0 && settledValue <= horizontal->maximum());
    QTest::qWait(80);
    QCOMPARE(horizontal->value(), settledValue);
    QVERIFY(!timeline.isProgrammaticScrollAnimating());
    Motion::setLevel(MotionLevel::Full);

    // Hiding a page during a programmatic fit settles to the latest range.
    timeline.setWorks({first, last});
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(timeline.isProgrammaticScrollAnimating(), 1000);
    timeline.hide();
    QTRY_VERIFY_WITH_TIMEOUT(!timeline.isProgrammaticScrollAnimating(), 1000);
    timeline.show();
    QVERIFY(QTest::qWaitForWindowExposed(&timeline));
    QTRY_VERIFY(!timeline.isProgrammaticScrollAnimating());
    QVERIFY(horizontal->value() > 0);
}

void PersonPageTest::actressTimelineZoomKeepsPointerAnchor()
{
    darkeye::ActressWorkTimeline timeline;
    timeline.resize(760, 180);
    darkeye::PersonWorkSummary work;
    work.id = 42;
    work.releaseDate = QStringLiteral("2020-06-18");
    auto first = work;
    first.id = 1;
    first.releaseDate = QStringLiteral("2000-01-01");
    auto last = work;
    last.id = 2;
    last.releaseDate = QStringLiteral("2030-12-31");
    auto earlier = first;
    earlier.id = 3;
    earlier.releaseDate = QStringLiteral("1999-12-31");
    auto later = last;
    later.id = 4;
    later.releaseDate = QStringLiteral("2031-01-01");
    timeline.setWorks({work, first, last, earlier, later});
    timeline.show();
    auto *scroll = timeline.findChild<QScrollArea *>();
    auto *canvas = timeline.findChild<QWidget *>(QStringLiteral("ActressWorkTimelineCanvas"));
    QVERIFY(scroll);
    QVERIFY(canvas);
    QTRY_VERIFY(scroll->horizontalScrollBar()->maximum() == 0);
    QCOMPARE(timeline.markerCount(), 5);
    QVERIFY(!timeline.markerCenter(earlier.id).isNull());
    QVERIFY(!timeline.markerCenter(later.id).isNull());
    QVERIFY(timeline.markerCenter(earlier.id) != timeline.markerCenter(first.id));
    QVERIFY(timeline.markerCenter(later.id) != timeline.markerCenter(last.id));
    QApplication::processEvents();
    const auto visibleX = [&] {
        return timeline.markerCenter(work.id).x() - scroll->horizontalScrollBar()->value();
    };
    const auto zoom = [&](int delta, int pixelDelta = 0) {
        const QPoint position(timeline.markerCenter(work.id));
        QWheelEvent event(position, canvas->mapToGlobal(position), QPoint(0, pixelDelta), QPoint(0, delta),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(canvas, &event);
        QApplication::processEvents();
    };
    const double initialScale = timeline.pixelsPerDay();
    zoom(0);
    QCOMPARE(timeline.pixelsPerDay(), initialScale);
    zoom(60);
    QVERIFY(qAbs(timeline.pixelsPerDay() / initialScale - qSqrt(1.2)) < 1e-6);
    zoom(-60);
    zoom(120, 20);
    QVERIFY(qAbs(timeline.pixelsPerDay() / initialScale - 1.2) < 1e-6);
    zoom(-120, -20);
    QVERIFY(qAbs(timeline.pixelsPerDay() / initialScale - 1.0) < 1e-6);
    for (int i = 0; i < 12; ++i) {
        const int anchorX = visibleX();
        zoom(120);
        QVERIFY(qAbs(visibleX() - anchorX) <= 2);
    }
    for (int i = 0; i < 50; ++i) {
        const int anchorX = visibleX();
        zoom(-120);
        auto *bar = scroll->horizontalScrollBar();
        const int markerX = timeline.markerCenter(work.id).x();
        const int boundedAnchor = qBound(markerX - bar->maximum(), anchorX, markerX);
        QVERIFY(qAbs(visibleX() - boundedAnchor) <= 2);
        QVERIFY(canvas->width() >= scroll->viewport()->width());
    }
    const double minimumScale = timeline.pixelsPerDay();
    QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
    const int firstX = timeline.markerCenter(first.id).x();
    const int lastX = timeline.markerCenter(last.id).x();
    QVERIFY(firstX >= 0);
    QVERIFY(lastX > firstX);
    QVERIFY(lastX < scroll->viewport()->width());
    zoom(-120);
    QCOMPARE(timeline.pixelsPerDay(), minimumScale);
    for (int i = 0; i < 90; ++i) zoom(120);
    QVERIFY(canvas->width() < QWIDGETSIZE_MAX);
    const int maximumAnchor = visibleX();
    zoom(120);
    QVERIFY(qAbs(visibleX() - maximumAnchor) <= 2);
}

void PersonPageTest::sortsPeopleByPrivateWorkCount()
{
    using darkeye::PersonKind;
    using darkeye::PersonSortOrder;
    QTemporaryDir data;
    QVERIFY(data.isValid());
    darkeye::SqliteConnection publicConnection;
    darkeye::SqliteConnection privateConnection;
    QVERIFY(publicConnection.open(data.filePath(QStringLiteral("public.db")), false));
    QVERIFY(privateConnection.open(data.filePath(QStringLiteral("private.db")), false));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(publicConnection, darkeye::DatabaseKind::Public));
    QVERIFY(darkeye::SchemaManager::initializeEmptyDatabase(privateConnection, darkeye::DatabaseKind::Private));

    darkeye::PersonRepository people(publicConnection.database());
    darkeye::WorkRepository works(publicConnection.database());
    darkeye::PrivateRepository privateData(privateConnection.database());
    darkeye::PersonQueryService queries(publicConnection.database(), privateConnection.database());
    darkeye::ThemeService themes(*qApp);
    QString error;
    for (const auto kind : {PersonKind::Actress, PersonKind::Actor}) {
        const auto zero = people.create(kind, QStringLiteral("Count zero"), {});
        const auto one = people.create(kind, QStringLiteral("Count one"), {});
        const auto two = people.create(kind, QStringLiteral("Count two"), {});
        QVERIFY(zero && one && two);
        const auto insert = [&](const QString &suffix, qint64 personId) {
            darkeye::Work work;
            work.serialNumber = (kind == PersonKind::Actress ? QStringLiteral("WA-") : QStringLiteral("MA-")) + suffix;
            const QList<qint64> ids{personId};
            return works.insertComplete(work, kind == PersonKind::Actress ? ids : QList<qint64>{},
                                        kind == PersonKind::Actor ? ids : QList<qint64>{}, {}, &error);
        };
        const auto publicOnly = insert(QStringLiteral("001"), *zero);
        const auto favoriteAndWatched = insert(QStringLiteral("002"), *one);
        const auto favorite = insert(QStringLiteral("003"), *two);
        const auto watched = insert(QStringLiteral("004"), *two);
        const auto deleted = insert(QStringLiteral("005"), *one);
        QVERIFY2(publicOnly && favoriteAndWatched && favorite && watched && deleted, qPrintable(error));
        QVERIFY(works.setDeleted(*deleted, true));
        const QString prefix = kind == PersonKind::Actress ? QStringLiteral("WA-") : QStringLiteral("MA-");
        QVERIFY(privateData.addFavoriteWork(*favoriteAndWatched, prefix + QStringLiteral("002")));
        QVERIFY(privateData.addFavoriteWork(*favorite, prefix + QStringLiteral("003")));
        QVERIFY(privateData.addFavoriteWork(*deleted, prefix + QStringLiteral("005")));
        const QString timestamp = QStringLiteral("2026-12-01 12:00:00");
        QVERIFY(privateData.addMasturbationRecord(*favoriteAndWatched, prefix + QStringLiteral("002"),
                                                  timestamp, {}, 3, {}));
        QVERIFY(privateData.addMasturbationRecord(*watched, prefix + QStringLiteral("004"),
                                                  timestamp, {}, 3, {}));

        darkeye::PersonPage page(kind, publicConnection.database(), privateConnection.database(), themes);
        page.initialize();
        const auto combos = page.findChildren<QComboBox *>();
        const auto sort = std::find_if(combos.cbegin(), combos.cend(), [](const QComboBox *combo) {
            return combo->findData(static_cast<int>(PersonSortOrder::PrivateWorkCountDescending)) >= 0;
        });
        QVERIFY(sort != combos.cend());
        QVERIFY((*sort)->findData(static_cast<int>(PersonSortOrder::PrivateWorkCountAscending)) >= 0);

        darkeye::PersonQuery query;
        query.filters.kind = kind;
        query.filters.name = QStringLiteral("Count");
        for (const auto order : {PersonSortOrder::PrivateWorkCountDescending,
                                 PersonSortOrder::PrivateWorkCountAscending}) {
            query.filters.sortOrder = order;
            const auto resolved = queries.resolve(query, error);
            QVERIFY2(resolved, qPrintable(error));
            const auto first = queries.page(*resolved, 2, 0, &error);
            const auto second = queries.page(*resolved, 2, 2, &error);
            QCOMPARE(first.size(), 2);
            QCOMPARE(second.size(), 1);
            const bool ascending = order == PersonSortOrder::PrivateWorkCountAscending;
            QCOMPARE(first[0].id, ascending ? *zero : *two);
            QCOMPARE(first[1].id, *one);
            QCOMPARE(second[0].id, ascending ? *two : *zero);
            QCOMPARE(queries.count(*resolved), std::optional<int>{3});
        }
    }
}

void PersonPageTest::refreshScrollPosition_data()
{
    QTest::addColumn<bool>("actress");
    QTest::newRow("actress") << true;
    QTest::newRow("actor") << false;
}

void PersonPageTest::refreshScrollPosition()
{
    QFETCH(bool, actress);
    using namespace darkeye;
    const auto kind = actress ? PersonKind::Actress : PersonKind::Actor;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SqliteConnection publicConnection;
    SqliteConnection privateConnection;
    QVERIFY(publicConnection.open(directory.filePath(QStringLiteral("public.db")), false));
    QVERIFY(privateConnection.open(directory.filePath(QStringLiteral("private.db")), false));
    QVERIFY(SchemaManager::initializeEmptyDatabase(publicConnection, DatabaseKind::Public));
    QVERIFY(SchemaManager::initializeEmptyDatabase(privateConnection, DatabaseKind::Private));
    PersonRepository people(publicConnection.database());
    PrivateRepository privateData(privateConnection.database());
    for (int index = 0; index < 150; ++index) {
        QVERIFY(people.create(kind, QStringLiteral("Person %1").arg(index), {}));
    }

    ThemeService themes(*qApp);
    PersonPage page(kind, publicConnection.database(), privateConnection.database(), themes);
    page.resize(400, 400);
    page.show();
    auto *area = dynamic_cast<LazyScrollArea *>(
        page.findChild<QScrollArea *>(QStringLiteral("DesignLazyScrollArea")));
    QVERIFY(area);
    auto *bar = area->verticalScrollBar();
    QTRY_VERIFY(bar->maximum() > 0);
    const int firstPageMaximum = bar->maximum();
    QVERIFY(area->loadNextPage());
    QTRY_VERIFY(bar->maximum() > firstPageMaximum);
    const int position = firstPageMaximum + 1;
    bar->setValue(position);

    const auto cards = area->findChildren<PersonCard *>();
    QSet<qint64> cardIds;
    for (const auto *card : cards) cardIds.insert(card->personId());
    QCOMPARE(cardIds.size(), cards.size());
    const QPointer<PersonCard> loadedCard(area->findChild<PersonCard *>());
    QVERIFY(loadedCard);
    const qint64 editedId = loadedCard->personId();
    auto details = people.findDetails(kind, editedId);
    QVERIFY(details && !details->names.isEmpty());
    const auto updatedName = QStringLiteral("Updated name");
    details->names.first().chinese = updatedName;
    const auto imagePath = directory.filePath(QStringLiteral("avatar.png"));
    QImage avatar(8, 8, QImage::Format_RGB32);
    avatar.fill(Qt::blue);
    QVERIFY(avatar.save(imagePath));
    details->imagePath = imagePath;
    QVERIFY(people.updateDetails(*details));
    if (actress) page.hide();
    page.refresh();
    QCOMPARE(bar->value(), position);
    QVERIFY(loadedCard);
    QCOMPARE(area->findChildren<PersonCard *>(), cards);
    QCOMPARE(loadedCard->name(), updatedName);
    QCOMPARE(loadedCard->avatar()->source(), imagePath);
    if (actress) page.show();
    QCOMPARE(bar->value(), position);

    const auto added = people.create(kind, QStringLiteral("Added person"), {});
    QVERIFY(added);
    page.refresh();
    QTRY_COMPARE(bar->value(), 0);
    QTRY_VERIFY(bar->maximum() > 0);
    bar->setValue(bar->maximum() / 2);
    QVERIFY(people.deletePerson(kind, *added));
    page.refresh();
    QTRY_COMPARE(bar->value(), 0);

    if (actress) {
        QTRY_VERIFY(bar->maximum() > 0);
        bar->setValue(bar->maximum() / 2);
        QVERIFY(privateData.addFavoriteActress(editedId, QStringLiteral("好き")));
        page.refresh();
        QTRY_COMPARE(bar->value(), 0);
        QTRY_VERIFY(bar->maximum() > 0);
        bar->setValue(bar->maximum() / 2);
        QVERIFY(privateData.removeFavoriteActress(editedId));
        page.refresh();
        QTRY_COMPARE(bar->value(), 0);
    }
}

void PersonPageTest::filtersActressesAndRespectsFavoriteScope()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection publicConnection;
    darkeye::SqliteConnection privateConnection;
    QString errorMessage;
    QVERIFY2(initializePersonDatabases(temporaryDirectory, publicConnection, privateConnection,
                                       &errorMessage), qPrintable(errorMessage));

    darkeye::PersonRepository people(publicConnection.database());
    const auto favoriteId = people.create(darkeye::PersonKind::Actress, QStringLiteral("收藏演员"),
                                          QStringLiteral("お気に入り"), &errorMessage);
    const auto otherId = people.create(darkeye::PersonKind::Actress, QStringLiteral("其他演员"),
                                       QStringLiteral("その他"), &errorMessage);
    QVERIFY2(favoriteId.has_value() && otherId.has_value(), qPrintable(errorMessage));
    darkeye::PrivateRepository privateData(privateConnection.database());
    QVERIFY2(
        privateData.addFavoriteActress(*favoriteId, QStringLiteral("お気に入り"), &errorMessage),
        qPrintable(errorMessage));

    using Condition = darkeye::PersonCondition;
    using Group = Condition::Group;
    using Operation = Group::Operation;
    darkeye::PersonCriteria favorite;
    favorite.name = QStringLiteral("お気に入り");
    favorite.exactName = true;
    darkeye::PersonCriteria other;
    other.name = QStringLiteral("其他");
    const Condition alternatives{Group{Operation::Any, {Condition{favorite}, Condition{other}}}};
    darkeye::PersonQuery query;
    query.filters.condition = alternatives;
    const darkeye::PersonQueryService queries(publicConnection.database(), privateConnection.database());
    auto resolved = queries.resolve(query, errorMessage);
    QVERIFY2(resolved, qPrintable(errorMessage));
    QCOMPARE(queries.page(*resolved, 1, 0).size(), 1);
    QCOMPARE(queries.count(*resolved), std::optional<int>{2});
    QCOMPARE(queries.matchingIds(*resolved), (std::optional{QSet<qint64>{*favoriteId, *otherId}}));

    const Condition excluded{Group{Operation::None, {Condition{favorite}}}};
    query.filters.condition = Condition{Group{Operation::All, {alternatives, excluded}}};
    resolved = queries.resolve(query, errorMessage);
    QVERIFY2(resolved, qPrintable(errorMessage));
    QCOMPARE(queries.matchingIds(*resolved), std::optional{QSet<qint64>{*otherId}});

    query.filters.condition = alternatives;
    query.scope = darkeye::PersonQueryScope::Favorites;
    query.filters.restrictToIncludedIds = true;
    query.filters.includedIds = {*otherId};
    resolved = queries.resolve(query, errorMessage);
    QVERIFY2(resolved, qPrintable(errorMessage));
    QCOMPARE(queries.count(*resolved), std::optional<int>{0});
    QCOMPARE(queries.matchingIds(*resolved), std::optional{QSet<qint64>{}});
    const darkeye::PersonQueryService missingFavorites(publicConnection.database(), publicConnection.database());
    QVERIFY(!missingFavorites.resolve(query, errorMessage));
    QVERIFY(!errorMessage.isEmpty());

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService themes(*application);
    darkeye::PersonPage page(darkeye::PersonKind::Actress, publicConnection.database(),
                             privateConnection.database(), themes);
    page.initialize();
    auto *area = dynamic_cast<darkeye::LazyScrollArea *>(
        page.findChild<QScrollArea *>(QStringLiteral("DesignLazyScrollArea")));
    auto *name = page.findChild<darkeye::CompleterLineEdit *>();
    QComboBox *scope = nullptr;
    for (auto *combo : page.findChildren<QComboBox *>()) {
        if (combo->findText(QStringLiteral("收藏库范围")) >= 0) {
            scope = combo;
            break;
        }
    }
    QVERIFY(area != nullptr);
    QVERIFY(name != nullptr);
    QVERIFY(scope != nullptr);
    QCOMPARE(area->itemCount(), 2);

    scope->setCurrentIndex(1);
    QTRY_COMPARE_WITH_TIMEOUT(area->itemCount(), 1, 500);
    QCOMPARE(page.filteredPersonIds(), QSet<qint64>{*favoriteId});
    name->setText(QStringLiteral("其他"));
    QTRY_COMPARE_WITH_TIMEOUT(area->itemCount(), 0, 500);
    scope->setCurrentIndex(0);
    QTRY_COMPARE_WITH_TIMEOUT(area->itemCount(), 1, 500);
    QCOMPARE(page.filteredPersonIds(), QSet<qint64>{*otherId});
}

void PersonPageTest::actressDetailDatesAlign()
{
    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    darkeye::ThemeService themes(*application);
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light));
    darkeye::PersonInfoPanel panel(themes, {});
    darkeye::PersonDetails details;
    details.kind = darkeye::PersonKind::Actress;
    details.birthday = QStringLiteral("1991-11-11");
    details.debutDate = QStringLiteral("2008-08-28");
    panel.setDetails(details, false);
    panel.resize(380, 600);
    panel.show();

    const QLabel *birthday = nullptr;
    const QLabel *debutDate = nullptr;
    for (const auto *label : panel.findChildren<QLabel *>()) {
        if (label->text() == QStringLiteral("1991年11月11日"))
            birthday = label;
        if (label->text() == QStringLiteral("2008年08月28日"))
            debutDate = label;
    }
    QVERIFY(birthday && debutDate);
    QCOMPARE(birthday->mapTo(&panel, QPoint()).x(), debutDate->mapTo(&panel, QPoint()).x());
    const QFontMetricsF metrics(birthday->font());
    for (const QChar digit : QStringLiteral("0123456789"))
        QCOMPARE(metrics.horizontalAdvance(digit), metrics.horizontalAdvance(QChar(u'0')));
    QCOMPARE(birthday->font(), debutDate->font());
}

void PersonPageTest::actressDetailUsesLocalizedName()
{
    const auto previousLocale = qApp->property(darkeye::settings::activeInterfaceLocaleProperty);
    const auto restoreLocale = qScopeGuard([previousLocale] {
        qApp->setProperty(darkeye::settings::activeInterfaceLocaleProperty, previousLocale);
    });
    darkeye::ThemeService themes(*qApp);
    darkeye::PersonDetails details;
    details.kind = darkeye::PersonKind::Actress;
    const QString chinese = QStringLiteral("中文名");
    const QString japanese = QStringLiteral("日本語名");
    const QString kana = QStringLiteral("にほんごめい");
    const QString english = QStringLiteral("English name");
    details.names.append({.chinese = chinese, .japanese = japanese, .english = english, .kana = kana});

    const auto displayedNames = [&themes](const darkeye::PersonDetails &person) {
        darkeye::PersonInfoPanel panel(themes);
        panel.setDetails(person);
        QStringList names;
        for (const auto *name : panel.findChildren<darkeye::ClickableLabel *>())
            names.append(name->text());
        return names;
    };

    qApp->setProperty(darkeye::settings::activeInterfaceLocaleProperty, QStringLiteral("zh_CN"));
    QCOMPARE(displayedNames(details), QStringList({chinese, japanese, english, kana}));
    details.names.first().chinese = japanese;
    QCOMPARE(displayedNames(details), QStringList({japanese, japanese, english, kana}));
    details.names.first().chinese = QStringLiteral("  ");
    QCOMPARE(displayedNames(details), QStringList({japanese, japanese, english, kana}));
    details.names.first().chinese = chinese;
    details.names.first().english.clear();
    QCOMPARE(displayedNames(details), QStringList({chinese, japanese, QStringLiteral("----"), kana}));
    details.names.first().english = english;

    qApp->setProperty(darkeye::settings::activeInterfaceLocaleProperty, QStringLiteral("zh_TW"));
    QCOMPARE(displayedNames(details), QStringList({chinese, japanese, english, kana}));
    const QString traditionalChinese = QStringLiteral("繁中姓名");
    details.names.first().traditionalChinese = traditionalChinese;
    QCOMPARE(displayedNames(details), QStringList({traditionalChinese, japanese, english, kana}));
    details.names.first().traditionalChinese = japanese;
    QCOMPARE(displayedNames(details), QStringList({japanese, japanese, english, kana}));

    qApp->setProperty(darkeye::settings::activeInterfaceLocaleProperty, QStringLiteral("ja"));
    QCOMPARE(displayedNames(details), QStringList({japanese, kana, english}));
    details.names.first().japanese.clear();
    QCOMPARE(displayedNames(details), QStringList({chinese, kana, english}));

    details.names.first().japanese = japanese;
    qApp->setProperty(darkeye::settings::activeInterfaceLocaleProperty, QStringLiteral("ko"));
    QCOMPARE(displayedNames(details), QStringList({japanese, kana, english}));
    details.names.first().korean = QStringLiteral("한국어 이름");
    QCOMPARE(displayedNames(details), QStringList({details.names.first().korean, japanese, kana, english}));
}

void PersonPageTest::nameEditorUsesInterfaceLanguageColumns()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    darkeye::SqliteConnection connection;
    QString error;
    QVERIFY2(connection.open(directory.filePath(QStringLiteral("public.db")), false, &error), qPrintable(error));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
        connection, darkeye::DatabaseKind::Public, &error), qPrintable(error));

    const auto previousLocale = qApp->property(darkeye::settings::activeInterfaceLocaleProperty);
    const auto restoreLocale = qScopeGuard([previousLocale] {
        qApp->setProperty(darkeye::settings::activeInterfaceLocaleProperty, previousLocale);
    });
    darkeye::ThemeService themes(*qApp);
    darkeye::PersonRepository people(connection.database());
    const QString simplified = QStringLiteral("简中姓名");
    const QString japanese = QStringLiteral("日本語の名前");
    const QString traditional = QStringLiteral("繁中藝名");
    const QString korean = QStringLiteral("한국어 이름");
    const QMap<QString, QList<int>> expectedColumns{
        {QStringLiteral("zh_CN"), {0, 1, 2, 3}}, {QStringLiteral("zh_TW"), {4, 1, 2, 3}},
        {QStringLiteral("ko"), {5, 1, 2, 3}}, {QStringLiteral("ja"), {1, 2, 3}},
    };
    for (const auto kind : {darkeye::PersonKind::Actress, darkeye::PersonKind::Actor}) {
        const auto id = people.create(kind, simplified, japanese, &error);
        QVERIFY2(id.has_value(), qPrintable(error));
        auto details = people.findDetails(kind, *id, &error);
        QVERIFY2(details.has_value(), qPrintable(error));
        details->names.first().traditionalChinese = traditional;
        details->names.first().korean = korean;
        QVERIFY2(people.updateDetails(*details, &error), qPrintable(error));

        for (auto locale = expectedColumns.cbegin(); locale != expectedColumns.cend(); ++locale) {
            qApp->setProperty(darkeye::settings::activeInterfaceLocaleProperty, locale.key());
            darkeye::PersonEditorPage editor(connection.database(), themes, {});
            QVERIFY(editor.loadPerson(kind, *id));
            QTableWidget *names = nullptr;
            for (auto *table : editor.findChildren<QTableWidget *>()) {
                if (table->property("testId") == QStringLiteral("PersonNameEditor"))
                    names = table;
            }
            QVERIFY(names);
            QList<int> visibleColumns;
            for (int visual = 0; visual < names->columnCount(); ++visual) {
                const int logical = names->horizontalHeader()->logicalIndex(visual);
                if (!names->isColumnHidden(logical))
                    visibleColumns.append(logical);
            }
            QCOMPARE(visibleColumns, locale.value());
            names->item(0, 2)->setText(locale.key());
            QVERIFY(editor.savePerson());
            const auto saved = people.findDetails(kind, *id, &error);
            QVERIFY2(saved.has_value(), qPrintable(error));
            QCOMPARE(saved->names.first().chinese, simplified);
            QCOMPARE(saved->names.first().japanese, japanese);
            QCOMPARE(saved->names.first().traditionalChinese, traditional);
            QCOMPARE(saved->names.first().korean, korean);

            darkeye::PersonSearch search;
            search.kind = kind;
            search.interfaceLocale = locale.key();
            search.name = korean;
            const auto result = people.search(search, &error);
            QCOMPARE(result.size(), 1);
            QCOMPARE(result.first().name, saved->names.first().displayName(locale.key()));
            QCOMPARE(people.findByName(kind, traditional), id);
        }
    }
}

void PersonPageTest::detailAndEditorCompletePersonRoundTrip()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection publicConnection;
    darkeye::SqliteConnection privateConnection;
    QString errorMessage;
    QVERIFY2(initializePersonDatabases(temporaryDirectory, publicConnection, privateConnection,
                                       &errorMessage), qPrintable(errorMessage));

    darkeye::PersonRepository people(publicConnection.database());
    const auto actressId = people.create(darkeye::PersonKind::Actress, QStringLiteral("详情演员"),
                                         QStringLiteral("詳細女優"), &errorMessage);
    QVERIFY2(actressId.has_value(), qPrintable(errorMessage));
    const auto referenceActressId = people.create(
        darkeye::PersonKind::Actress, QStringLiteral("参考演员"), QStringLiteral("参考女優"),
        &errorMessage);
    const auto zeroActressId = people.create(
        darkeye::PersonKind::Actress, QStringLiteral("零值演员"), QStringLiteral("零値女優"),
        &errorMessage);
    QVERIFY2(referenceActressId.has_value(), qPrintable(errorMessage));
    QVERIFY2(zeroActressId.has_value(), qPrintable(errorMessage));
    QSqlQuery fixture(publicConnection.database());
    fixture.prepare(QStringLiteral(
        "UPDATE actress SET height=?,bust=?,waist=?,hip=?,cup=? WHERE actress_id=?"));
    const auto updateBody = [&fixture](qint64 id, int height, int bust, int waist, int hip,
                                       const QString &cup) {
        fixture.bindValue(0, height);
        fixture.bindValue(1, bust);
        fixture.bindValue(2, waist);
        fixture.bindValue(3, hip);
        fixture.bindValue(4, cup);
        fixture.bindValue(5, id);
        return fixture.exec();
    };
    QVERIFY(updateBody(*actressId, 162, 88, 58, 87, QStringLiteral("F")));
    QVERIFY(updateBody(*referenceActressId, 168, 90, 60, 89, QStringLiteral("G")));
    QVERIFY(updateBody(*zeroActressId, 0, 0, 0, 0, QStringLiteral("A")));
    darkeye::WorkRepository works(publicConnection.database());
    darkeye::Work work;
    work.serialNumber = QStringLiteral("PERSON-001");
    work.japaneseTitle = QStringLiteral("不能回退到日文标题");
    const auto workId = works.insertComplete(work, {*actressId}, {}, {1, 2}, &errorMessage);
    QVERIFY2(workId.has_value(), qPrintable(errorMessage));
    darkeye::Work deletedWork;
    deletedWork.serialNumber = QStringLiteral("PERSON-DELETED");
    deletedWork.chineseTitle = QStringLiteral("软删除仍读取");
    const auto deletedWorkId = works.insertComplete(
        deletedWork, {*actressId}, {}, {}, &errorMessage);
    QVERIFY2(deletedWorkId.has_value(), qPrintable(errorMessage));
    QVERIFY2(works.setDeleted(*deletedWorkId, true, &errorMessage), qPrintable(errorMessage));

    const auto sqlAligned = people.findDetails(darkeye::PersonKind::Actress, *actressId,
                                               &errorMessage);
    QVERIFY2(sqlAligned.has_value(), qPrintable(errorMessage));
    QCOMPARE(sqlAligned->bodyReference.size(), 2);
    QCOMPARE(sqlAligned->works.size(), 3);
    QSet<int> timelineTags;
    bool foundEmptyChineseTitle = false;
    bool foundDeletedWork = false;
    for (const auto &item : sqlAligned->works)
    {
        if (item.serialNumber == work.serialNumber)
            foundEmptyChineseTitle = item.title.isEmpty();
        if (item.serialNumber == deletedWork.serialNumber)
            foundDeletedWork = true;
        if (item.highlightTagId > 0) timelineTags.insert(item.highlightTagId);
    }
    QVERIFY(foundEmptyChineseTitle);
    QVERIFY(foundDeletedWork);
    QCOMPARE(timelineTags, QSet<int>({1, 2}));

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService themes(*application);
    darkeye::PersonDetailPage detail(publicConnection.database(),
                                     privateConnection.database(), themes);
    QVERIFY(detail.showPerson(*actressId));
    QCOMPARE(detail.currentPersonId(), *actressId);
    auto *panel = detail.findChild<darkeye::PersonInfoPanel *>(QStringLiteral("PersonInfoPanel"));
    auto *workTable = detail.findChild<QTableWidget *>(QStringLiteral("PersonWorkTable"));
    auto *timeline = detail.findChild<darkeye::ActressWorkTimeline *>(
        QStringLiteral("ActressWorkTimeline"));
    auto *heart = detail.findChild<darkeye::HeartLabel *>(QStringLiteral("PersonFavoriteButton"));
    auto *radar = detail.findChild<QWidget *>(QStringLiteral("DesignRadarChart"));
    auto *portrait = detail.findChild<QWidget *>(QStringLiteral("PersonDetailAvatar"));
    auto *scroll = detail.findChild<QScrollArea *>();
    auto *aliases = detail.findChild<darkeye::TokenCollapsibleSection *>();
    QVERIFY(panel != nullptr);
    QVERIFY(workTable != nullptr);
    QVERIFY(timeline == nullptr);
    QVERIFY(heart != nullptr);
    QVERIFY(radar != nullptr);
    QVERIFY(portrait != nullptr);
    QVERIFY(scroll != nullptr);
    QVERIFY(aliases != nullptr);
    auto *aliasToggle = aliases->findChild<QToolButton *>();
    QVERIFY(aliasToggle != nullptr);
    detail.resize(800, 700);
    detail.show();
    QCoreApplication::processEvents();
    QVERIFY(aliases->graphicsEffect() == nullptr);
    QVERIFY(aliasToggle->graphicsEffect() == nullptr);
    QVERIFY(panel->height() > panel->width());
    QCOMPARE(panel->width(), 360);
    QVERIFY(!scroll->horizontalScrollBar()->isVisible());
    QVERIFY(qAbs(panel->geometry().center().x() - scroll->widget()->rect().center().x()) <= 1);
    QVERIFY(portrait->geometry().bottom() < radar->geometry().top());
    QCOMPARE(portrait->geometry().center().x(), radar->geometry().center().x());
    QVERIFY(radar->geometry().bottom() < aliases->geometry().top());
    QCOMPARE(aliasToggle->text(), QStringLiteral("别名（0）"));
    QVERIFY(!aliases->isExpanded());
    detail.resize(800, scroll->widget()->sizeHint().height() + 4);
    QTRY_COMPARE(scroll->verticalScrollBar()->maximum(), 0);
    const QRect collapsedToggle(aliasToggle->mapTo(&detail, QPoint()), aliasToggle->size());
    aliasToggle->click();
    QVERIFY(aliases->contentWidget()->isVisible());
    QTRY_VERIFY(scroll->verticalScrollBar()->maximum() > 0);
    QCOMPARE(QRect(aliasToggle->mapTo(&detail, QPoint()), aliasToggle->size()), collapsedToggle);
    auto *emptyAliases = aliases->contentWidget()->findChild<QLabel *>();
    QVERIFY(emptyAliases && emptyAliases->isVisible());
    QCOMPARE(emptyAliases->text(), QStringLiteral("暂无别名"));
    auto *verticalBar = scroll->verticalScrollBar();
    verticalBar->setValue(verticalBar->maximum());
    QVERIFY(verticalBar->value() > 0);
    QTest::mouseClick(aliasToggle, Qt::LeftButton);
    QVERIFY(!aliases->contentWidget()->isVisible());
    QCOMPARE(verticalBar->maximum(), 0);
    QCOMPARE(verticalBar->value(), 0);
    QCOMPARE(QRect(aliasToggle->mapTo(&detail, QPoint()), aliasToggle->size()), collapsedToggle);
    detail.resize(340, 330);
    auto *horizontalBar = scroll->horizontalScrollBar();
    QTRY_VERIFY(horizontalBar->isVisible());
    QCOMPARE(panel->width(), 360);
    QCOMPARE(horizontalBar->maximum(), 360 - scroll->viewport()->width());
    QVERIFY(horizontalBar->maximum() > 0);
    QVERIFY(scroll->verticalScrollBar()->maximum() > 0);
    horizontalBar->setValue(horizontalBar->maximum());
    QCOMPARE(panel->mapTo(scroll->viewport(), panel->rect().topRight()).x(),
             scroll->viewport()->rect().right());
    detail.resize(360, 330);
    QTRY_VERIFY(!horizontalBar->isVisible());
    QCOMPARE(panel->width(), 360);

    QCOMPARE(workTable->rowCount(), 3);
    auto *radarChart = static_cast<darkeye::RadarChartWidget *>(radar);
    QCOMPARE(radarChart->categories(),
             QStringList({QStringLiteral("身高"), QStringLiteral("罩杯"),
                          QStringLiteral("胸围"), QStringLiteral("腰围"),
                          QStringLiteral("臀围")}));
    QCOMPARE(radarChart->values().size(), 5);

    auto partialDetails = *sqlAligned;
    partialDetails.waist.reset();
    darkeye::PersonBodyMetrics shorterReference;
    shorterReference.height = 150;
    partialDetails.bodyReference.append(shorterReference);
    darkeye::PersonInfoPanel partialPanel(themes);
    partialPanel.setDetails(partialDetails);
    auto *partialRadar = static_cast<darkeye::RadarChartWidget *>(
        partialPanel.findChild<QWidget *>(QStringLiteral("DesignRadarChart")));
    QVERIFY(partialRadar);
    const auto partialValues = partialRadar->values();
    QCOMPARE(partialValues.size(), 5);
    QCOMPARE(partialValues.at(0), 0.5);
    QVERIFY(qIsFinite(partialValues.at(1)));
    QVERIFY(qIsFinite(partialValues.at(2)));
    QVERIFY(qIsNaN(partialValues.at(3)));
    QVERIFY(qIsFinite(partialValues.at(4)));

    QCOMPARE(workTable->item(0, 0)->text(), QStringLiteral("PERSON-001"));
    QTest::mouseClick(heart, Qt::LeftButton);
    darkeye::PrivateRepository privateData(privateConnection.database());
    QVERIFY(privateData.isFavoriteActress(*actressId));
    QVERIFY(detail.showPerson(*actressId));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(detail.findChild<darkeye::HeartLabel *>(QStringLiteral("PersonFavoriteButton")),
             heart);

    const QString imageDirectory =
        QDir(temporaryDirectory.path()).filePath(QStringLiteral("actressimages"));
    darkeye::ModifyActressPage editor(publicConnection.database(), themes, imageDirectory);
    QVERIFY(editor.loadActress(*actressId));
    QComboBox *cup = nullptr;
    for (QComboBox *combo : editor.findChildren<QComboBox *>())
    {
        if (combo->property("testId") == QStringLiteral("PersonCupInput"))
            cup = combo;
    }
    QVERIFY(cup != nullptr);
    QVERIFY(!cup->isEditable());
    QCOMPARE(cup->count(), 17);
    for (int index = 0; index < cup->count(); ++index)
        QCOMPARE(cup->itemText(index), QString(QChar('A' + index)));
    QJsonObject alias;
    alias.insert(QStringLiteral("jp"), QStringLiteral("采集艺名"));
    alias.insert(QStringLiteral("kana"), QStringLiteral("げいめい"));
    alias.insert(QStringLiteral("en"), QStringLiteral("Captured Alias"));
    QJsonObject captureData;
    captureData.insert(QStringLiteral("日文名"), QStringLiteral("采集日文名"));
    captureData.insert(QStringLiteral("假名"), QStringLiteral("さいしゅう"));
    captureData.insert(QStringLiteral("英文名"), QStringLiteral("Captured Name"));
    captureData.insert(QStringLiteral("身高"), 166);
    captureData.insert(QStringLiteral("胸围"), 88);
    captureData.insert(QStringLiteral("腰围"), 57);
    captureData.insert(QStringLiteral("臀围"), 86);
    captureData.insert(QStringLiteral("罩杯"), QStringLiteral("Q"));
    captureData.insert(QStringLiteral("出生日期"), QStringLiteral("2000-01-02"));
    captureData.insert(QStringLiteral("出身地"), QStringLiteral(" 東京都 "));
    captureData.insert(QStringLiteral("出道日期"), QStringLiteral("2020-03-04"));
    captureData.insert(QStringLiteral("minnano_actress_id"), QStringLiteral("12345"));
    captureData.insert(QStringLiteral("alias_chain"), QJsonArray{alias});
    QJsonObject context;
    context.insert(QStringLiteral("actress_id"), *actressId);
    QJsonObject capture;
    capture.insert(QStringLiteral("context"), context);
    capture.insert(QStringLiteral("data"), captureData);
    QString captureError;
    QVERIFY2(editor.applyCapture(capture, &captureError), qPrintable(captureError));
    QCOMPARE(cup->currentText(), QStringLiteral("Q"));
    QSpinBox *capturedHeight = nullptr;
    QLineEdit *capturedMinnano = nullptr;
    QLineEdit *birthplace = nullptr;
    for (QSpinBox *spinBox : editor.findChildren<QSpinBox *>())
    {
        if (spinBox->property("testId") == QStringLiteral("PersonHeightInput"))
            capturedHeight = spinBox;
    }
    for (QLineEdit *lineEdit : editor.findChildren<QLineEdit *>())
    {
        if (lineEdit->property("testId") == QStringLiteral("PersonMinnanoInput"))
            capturedMinnano = lineEdit;
        if (lineEdit->property("testId") == QStringLiteral("PersonBirthplaceInput"))
            birthplace = lineEdit;
    }
    QVERIFY(capturedHeight != nullptr);
    QCOMPARE(capturedHeight->value(), 166);
    QVERIFY(capturedMinnano != nullptr);
    QCOMPARE(capturedMinnano->text(), QStringLiteral("12345"));
    QVERIFY(birthplace);
    QCOMPARE(birthplace->text(), QStringLiteral("東京都"));
    captureData.remove(QStringLiteral("出身地"));
    QVERIFY(editor.applyCapture(captureData, &captureError));
    QCOMPARE(birthplace->text(), QStringLiteral("東京都"));
    captureData.insert(QStringLiteral("出身地"), QStringLiteral(""));
    QVERIFY(editor.applyCapture(captureData, &captureError));
    QVERIFY(birthplace->text().isEmpty());
    auto *capturedNames = editor.findChild<QTableWidget *>(QStringLiteral("DesignTableWidget"));
    QVERIFY(capturedNames != nullptr);
    QCOMPARE(capturedNames->item(0, 1)->text(), QStringLiteral("采集日文名"));
    QCOMPARE(capturedNames->item(1, 1)->text(), QStringLiteral("采集艺名"));
    QVERIFY(editor.loadActress(*actressId));
    const auto uncommitted =
        people.findDetails(darkeye::PersonKind::Actress, *actressId, &errorMessage);
    QVERIFY2(uncommitted.has_value(), qPrintable(errorMessage));
    QVERIFY(uncommitted->height != 166);
    QVERIFY(birthplace->text().isEmpty());
    auto *nameTable = editor.findChild<QTableWidget *>(QStringLiteral("DesignTableWidget"));
    QPushButton *addName = nullptr;
    QPushButton *moveNameUp = nullptr;
    for (QPushButton *button : editor.findChildren<QPushButton *>())
    {
        if (button->property("testId") == QStringLiteral("PersonAddNameButton"))
            addName = button;
        if (button->property("testId") == QStringLiteral("PersonMoveNameUpButton"))
            moveNameUp = button;
    }
    auto *notes = editor.findChild<darkeye::WikiTextEdit *>();
    auto *imageDrop =
        editor.findChild<darkeye::ImageDropWidget *>(QStringLiteral("PersonImageDropWidget"));
    QVERIFY(nameTable != nullptr);
    QVERIFY(addName != nullptr);
    QVERIFY(moveNameUp != nullptr);
    QVERIFY(notes != nullptr);
    QVERIFY(notes->completerList().contains(QStringLiteral("PERSON-001")));
    QVERIFY(imageDrop != nullptr);
    QPushButton *save = nullptr;
    for (QPushButton *button : editor.findChildren<QPushButton *>())
    {
        if (button->property("testId") == QStringLiteral("PersonSaveButton"))
            save = button;
    }
    QVERIFY(save != nullptr);
    QVERIFY(!save->isEnabled());
    const QString originalCup = cup->currentText();
    cup->setCurrentText(QStringLiteral("Q"));
    QVERIFY(save->isEnabled());
    QVERIFY(cup->property("personModified").toBool());
    cup->setCurrentIndex(cup->findText(originalCup));
    QVERIFY(!save->isEnabled());
    QVERIFY(!cup->property("personModified").toBool());
    cup->setCurrentText(QStringLiteral("Q"));
    nameTable->item(0, 0)->setText(QStringLiteral("修改后姓名"));
    QVERIFY(save->isEnabled());
    addName->click();
    nameTable->item(1, 1)->setText(QStringLiteral("旧艺名"));
    nameTable->selectRow(1);
    moveNameUp->click();
    notes->setPlainText(QStringLiteral("修改后的备注"));
    birthplace->setText(QStringLiteral(" 大阪府 "));
    const QString sourceImage =
        QDir(temporaryDirectory.path()).filePath(QStringLiteral("source-avatar.png"));
    QImage avatar(24, 32, QImage::Format_ARGB32);
    avatar.fill(QColor(80, 120, 200, 180));
    QVERIFY(avatar.save(sourceImage));
    imageDrop->setImagePath(sourceImage);
    QSignalSpy savedSignal(&editor, &darkeye::ModifyActressPage::personSaved);
    QVERIFY(editor.savePerson());
    QCOMPARE(savedSignal.count(), 1);
    QVERIFY(!save->isEnabled());

    const auto saved = people.findDetails(darkeye::PersonKind::Actress, *actressId, &errorMessage);
    QVERIFY2(saved.has_value(), qPrintable(errorMessage));
    QCOMPARE(saved->names.size(), 2);
    QCOMPARE(saved->names.first().japanese, QStringLiteral("旧艺名"));
    QCOMPARE(saved->names.last().chinese, QStringLiteral("修改后姓名"));
    QCOMPARE(saved->notes, QStringLiteral("修改后的备注"));
    QCOMPARE(saved->birthplace, QStringLiteral("大阪府"));
    QCOMPARE(birthplace->text(), saved->birthplace);
    QCOMPARE(saved->cup, QStringLiteral("Q"));
    QCOMPARE(cup->currentText(), QStringLiteral("Q"));
    QVERIFY(cup->styleSheet().isEmpty());
    QCOMPARE(saved->imagePath, QStringLiteral("%1-旧艺名.jpg").arg(*actressId));
    const QString storedImage = QDir(imageDirectory).filePath(saved->imagePath);
    QVERIFY(QFileInfo::exists(storedImage));
    QVERIFY(!QImage(storedImage).isNull());
    QVERIFY(detail.showPerson(*actressId));
    QCOMPARE(workTable->rowCount(), 3);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(aliasToggle->text(), QStringLiteral("别名（1）"));
    QVERIFY(!aliases->isExpanded());
    for (const auto *label : panel->findChildren<QLabel *>())
    {
        if (label->text() == QStringLiteral("修改后姓名"))
            QVERIFY(aliases->contentWidget()->isAncestorOf(label));
    }
    QCoreApplication::processEvents();
    const int collapsedScrollLimit = verticalBar->maximum();
    aliasToggle->click();
    QVERIFY(aliases->contentWidget()->isVisible());
    const auto aliasLabels = aliases->contentWidget()->findChildren<QLabel *>();
    QVERIFY(std::any_of(aliasLabels.cbegin(), aliasLabels.cend(), [](const QLabel *label) {
        return label->isVisible() && label->text() == QStringLiteral("修改后姓名");
    }));
    QTRY_VERIFY(verticalBar->maximum() > collapsedScrollLimit);
    const int expandedScrollLimit = verticalBar->maximum();
    verticalBar->setValue(expandedScrollLimit);
    QVERIFY(scroll->viewport()->rect().contains(aliasToggle->mapTo(
        scroll->viewport(), aliasToggle->rect().center())));
    QTest::mouseClick(aliasToggle, Qt::LeftButton);
    QVERIFY(!aliases->isExpanded());
    const int newScrollLimit = verticalBar->maximum();
    QVERIFY(newScrollLimit < expandedScrollLimit);
    QCOMPARE(verticalBar->value(), newScrollLimit);
    QCoreApplication::processEvents();
    QCOMPARE(verticalBar->value(), newScrollLimit);
    QCOMPARE(verticalBar->maximum(), newScrollLimit);
    aliasToggle->click();
    QVERIFY(detail.showPerson(*actressId));
    QVERIFY(aliases->isExpanded());
    QVERIFY(detail.showPerson(*referenceActressId));
    QVERIFY(!aliases->isExpanded());
    QCOMPARE(aliasToggle->text(), QStringLiteral("别名（0）"));
}

DARKEYE_TEST_MAIN(PersonPageTest, QApplication)
#include "PersonPageTest.moc"
