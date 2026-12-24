#include "gui_test_logging.h"
#include "grpfilemanagerwindow.h"
#include <libduke/grp.h>
#include <QApplication>
#include <QAction>
#include <QDataStream>
#include <QPlainTextEdit>
#include <QLabel>
#include <QListWidget>
#include <QSpinBox>
#include <QMenu>
#include <QAbstractButton>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QScrollBar>
#include <QStatusBar>
#include <QUndoStack>
#include <QtPlugin>
#include <functional>

#ifdef DUKE_BUILDER_STATIC_MINIMAL_PLUGIN
Q_IMPORT_PLUGIN(QMinimalIntegrationPlugin)
#endif

#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

struct GrpFileManagerTest {
    static bool create(GrpFileManagerWindow &window, const QString &path)
    {
        return window.createArchive(path);
    }
    static bool append(GrpFileManagerWindow &window, const QStringList &paths)
    {
        return window.appendFiles(paths);
    }
    static bool save(GrpFileManagerWindow &window)
    {
        return window.saveArchive();
    }
    static bool dirty(const GrpFileManagerWindow &window)
    {
        return window.m_dirty;
    }
    static bool load(GrpFileManagerWindow &window, const QString &path)
    {
        return window.loadArchive(path);
    }
    static bool replace(GrpFileManagerWindow &window, const QString &path)
    {
        return window.replaceSelected(path);
    }
    static void remove(GrpFileManagerWindow &window)
    {
        window.deleteSelected();
    }
    static QUndoStack *history(GrpFileManagerWindow &window)
    {
        return window.m_history;
    }
    static QTreeWidget *list(GrpFileManagerWindow &window)
    {
        return window.m_files;
    }
    static bool extract(GrpFileManagerWindow &window, const std::vector<int> &rows, const QString &path)
    {
        return window.extractFiles(rows, path);
    }
};

static void write(const QString &path, const QByteArray &data)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), "Write fixture");
}

static QByteArray read(const QString &path)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::ReadOnly), "Read fixture");
    return file.readAll();
}

struct Choice {
    QString action;
    bool all = false;
};
static bool choices(const std::vector<Choice> &responses, const std::function<bool()> &operation)
{
    std::size_t index = 0;
    const char *failure = nullptr;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, [&] {
        auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!dialog) {
            return;
        }
        if (index >= responses.size() || !dialog->checkBox()) {
            failure = "Unexpected prompt or missing apply-to-all checkbox";
            dialog->reject();
            return;
        }
        const auto response = responses[index++];
        dialog->checkBox()->setChecked(response.all);
        for (auto *button : dialog->buttons()) {
            if (button->text() == response.action
                || (response.action == "Cancel" && dialog->standardButton(button) == QMessageBox::Cancel)) {
                button->click();
                return;
            }
        }
        failure = "Expected conflict action missing";
        dialog->reject();
    });
    timer.start(1);
    const bool result = operation();
    timer.stop();
    QVERIFY2(!failure, failure);
    QCOMPARE(index, responses.size());
    return result;
}

static std::vector<std::pair<QString, QByteArray>> members(const QString &path)
{
    auto *grp = duke_grp_new();
    QVERIFY2(grp && duke_grp_open_filename(grp, QFile::encodeName(path).constData()) && duke_grp_read_entries_full(grp),
             "Read saved archive");
    std::vector<std::pair<QString, QByteArray>> result;
    for (uint32_t i = 0; i < grp->header.entry_count; ++i) {
        auto *entry = duke_grp_get_entry_by_index(grp, i);
        void *data = nullptr;
        size_t size;
        const bool sizeRead = duke_grp_get_file_data_by_index(grp, i, &data, &size);
        QVERIFY2(entry && sizeRead, "Read member data");
        result.emplace_back(QString::fromLocal8Bit(entry->filename),
                            QByteArray(static_cast<const char *>(data), qsizetype(size)));
    }
    duke_grp_free(grp);
    return result;
}

namespace {
struct GrpManagerFixture {
    QTemporaryDir directory;
    GrpFileManagerWindow window;
    QAction *saveAction = window.findChild<QAction *>("grpSaveAction");
    QAction *replaceAction = window.findChild<QAction *>("grpReplaceAction");
    QAction *extractAction = window.findChild<QAction *>("grpExtractAction");
    QAction *selectAllAction = window.findChild<QAction *>("grpSelectAllAction");
    QUndoStack *history = GrpFileManagerTest::history(window);
    QTreeWidget *list = GrpFileManagerTest::list(window);
    const QString archive = directory.filePath("test.grp");

    QString path(const QString &name) const
    {
        return directory.filePath(name);
    }

    GrpManagerFixture()
    {
        QVERIFY2(saveAction && replaceAction && extractAction && selectAllAction, "Shared archive actions exist");
        QVERIFY(history);
        QVERIFY(list);
        QVERIFY(directory.isValid());
        QDir root(directory.path());
        for (const auto *name : {"one", "two", "out", "cancel"}) {
            QVERIFY2(root.mkdir(name), "Fixture directory");
        }
        for (const auto *name : {"A.TXT", "B.TXT", "E.TXT"}) {
            write(path("one/" + QString(name)), "original");
            write(path("two/" + QString(name)), "replacement");
        }
        write(path("two/C.TXT"), "new");
        write(path("two/D.TXT"), "cancelled");
    }

    void createArchive()
    {
        QVERIFY(GrpFileManagerTest::create(window, archive));
        // Save the fourth entry separately so undo can cross the save point.
        QVERIFY(GrpFileManagerTest::append(window, {path("two/A.TXT"), path("two/B.TXT"), path("two/C.TXT")}));
        QVERIFY(GrpFileManagerTest::append(window, {path("two/E.TXT")}));
        QVERIFY(GrpFileManagerTest::save(window));
    }
};
}

class GrpFileManagerWindowTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void testAppendConflicts();
    void testExtractionConflicts();
    void testSelectionAndHistory();
    void testBatchAppendAndContextMenu();
    void testArchivePreviews();
    void testInvalidArchivePreservesSession();
};

void GrpFileManagerWindowTest::initTestCase()
{
    configureGuiTestPlatform();
}

void GrpFileManagerWindowTest::testInvalidArchivePreservesSession()
{
    GrpManagerFixture fixture;
    fixture.createArchive();
    const auto original = read(fixture.archive);
    const auto history = fixture.history->index();
    const auto path = fixture.path("broken.grp");
    auto badMagic = original;
    badMagic[0] = 'X';
    for (const auto &data : {badMagic, original.left(10), original.chopped(1)}) {
        write(path, data);
        bool warned = false;
        QTimer responder;
        connect(&responder, &QTimer::timeout, [&] {
            if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                warned = message->icon() == QMessageBox::Critical;
                message->accept();
            }
        });
        responder.start(5);
        QVERIFY(!GrpFileManagerTest::load(fixture.window, path));
        QVERIFY(warned);
        QCOMPARE(fixture.list->topLevelItemCount(), 4);
        QCOMPARE(fixture.history->index(), history);
        QVERIFY(!GrpFileManagerTest::dirty(fixture.window));
        QCOMPARE(read(fixture.archive), original);
    }
}

void GrpFileManagerWindowTest::testAppendConflicts()
{
    GrpManagerFixture fixture;
    auto &window = fixture.window;
    QVERIFY2(!fixture.saveAction->isEnabled() && !fixture.replaceAction->isEnabled()
                 && !fixture.extractAction->isEnabled(),
             "Archive actions disabled before opening archive");
    QVERIFY2(GrpFileManagerTest::create(window, fixture.archive), "Create archive");
    QVERIFY2(GrpFileManagerTest::append(window, {fixture.path("one/A.TXT"), fixture.path("one/B.TXT")}),
             "Initial append");
    QVERIFY2(GrpFileManagerTest::save(window), "Initial save");
    QVERIFY2(choices({{"Skip", true}},
                     [&] {
                         return GrpFileManagerTest::append(
                             window, {fixture.path("two/A.TXT"), fixture.path("two/B.TXT"), fixture.path("two/C.TXT")});
                     }),
             "Skip all conflicts still appends new names");
    QVERIFY2(GrpFileManagerTest::save(window), "Save skipped batch");
    auto saved = members(fixture.archive);
    QVERIFY2(saved.size() == 3 && saved[0].second == "original" && saved[1].second == "original"
                 && saved[2].first == "C.TXT",
             "Skip preserves originals and order");
    QVERIFY2(choices({{"Replace", true}},
                     [&] {
                         return GrpFileManagerTest::append(window,
                                                           {fixture.path("two/A.TXT"), fixture.path("two/B.TXT")});
                     }),
             "Replace all conflicts");
    QVERIFY2(GrpFileManagerTest::save(window), "Save replaced batch");
    saved = members(fixture.archive);
    QVERIFY2(saved.size() == 3 && saved[0].first == "A.TXT" && saved[1].first == "B.TXT"
                 && saved[0].second == "replacement" && saved[1].second == "replacement",
             "Replace retains entry order");
    QVERIFY2(!choices({{"Replace"}, {"Cancel"}},
                      [&] {
                          return GrpFileManagerTest::append(
                              window,
                              {fixture.path("one/A.TXT"), fixture.path("two/D.TXT"), fixture.path("one/B.TXT")});
                      }),
             "Cancel append");
    QVERIFY2(!GrpFileManagerTest::dirty(window), "Cancelled append retains clean state");
    QVERIFY2(GrpFileManagerTest::save(window) && members(fixture.archive) == saved,
             "Cancel rolls back replacements and additions");
    QVERIFY2(choices({{"Skip", true}},
                     [&] {
                         return GrpFileManagerTest::append(window,
                                                           {fixture.path("one/A.TXT"), fixture.path("one/B.TXT")});
                     })
                 && !GrpFileManagerTest::dirty(window),
             "All-skipped append does not dirty archive");
    QVERIFY2(choices({{"Replace"}},
                     [&] {
                         return GrpFileManagerTest::append(window,
                                                           {fixture.path("one/E.TXT"), fixture.path("two/E.TXT")});
                     }),
             "Duplicates within one input batch use conflict choices");
    QVERIFY2(GrpFileManagerTest::save(window), "Save duplicate-input batch");
    saved = members(fixture.archive);
    QVERIFY2(saved.size() == 4 && saved[3].second == "replacement", "Last replacement wins within batch");
}

void GrpFileManagerWindowTest::testExtractionConflicts()
{
    GrpManagerFixture fixture;
    auto &window = fixture.window;
    fixture.createArchive();
    const auto saved = members(fixture.archive);
    write(fixture.path("out/A.TXT"), "keep");
    write(fixture.path("out/B.TXT"), "keep");
    QVERIFY2(choices({{"Skip", true}},
                     [&] {
                         return GrpFileManagerTest::extract(window, {0, 1, 2, 3}, fixture.path("out"));
                     }),
             "Extraction skip all");
    QVERIFY2(read(fixture.path("out/A.TXT")) == "keep" && read(fixture.path("out/B.TXT")) == "keep"
                 && read(fixture.path("out/C.TXT")) == "new" && read(fixture.path("out/E.TXT")) == "replacement",
             "Skip existing, extract new files");
    QVERIFY2(choices({{"Replace", true}},
                     [&] {
                         return GrpFileManagerTest::extract(window, {0, 1, 2, 3}, fixture.path("out"));
                     }),
             "Extraction replace all");
    QVERIFY2(read(fixture.path("out/A.TXT")) == "replacement" && read(fixture.path("out/B.TXT")) == "replacement",
             "Confirmed overwrite succeeds");
    write(fixture.path("cancel/A.TXT"), "keep A");
    write(fixture.path("cancel/B.TXT"), "keep B");
    QVERIFY2(!choices({{"Replace"}, {"Cancel"}},
                      [&] {
                          return GrpFileManagerTest::extract(window, {2, 0, 1}, fixture.path("cancel"));
                      }),
             "Cancel extraction conflicts");
    QVERIFY2(!QFileInfo::exists(fixture.path("cancel/C.TXT")) && read(fixture.path("cancel/A.TXT")) == "keep A"
                 && read(fixture.path("cancel/B.TXT")) == "keep B",
             "Cancelled preflight writes no files");
    QVERIFY2(!GrpFileManagerTest::dirty(window) && members(fixture.archive) == saved,
             "Extraction does not modify archive");
}

void GrpFileManagerWindowTest::testSelectionAndHistory()
{
    GrpManagerFixture fixture;
    auto &window = fixture.window;
    fixture.createArchive();
    fixture.selectAllAction->trigger();
    QVERIFY2(fixture.list->selectedItems().size() == 4 && fixture.extractAction->isEnabled()
                 && !fixture.replaceAction->isEnabled(),
             "Select All enables batch extraction and disables single-file replacement");
    QVERIFY2(window.statusBar()->currentMessage().contains("4 selected"), "Selection count updates in status bar");
    fixture.list->clearSelection();
    QVERIFY2(!fixture.extractAction->isEnabled() && window.statusBar()->currentMessage().contains("0 selected"),
             "Clearing selection updates action state and summary");
    QVERIFY2(fixture.list->topLevelItem(3)->text(3).isEmpty(), "Save clears change markers");
    fixture.history->undo();
    QVERIFY2(fixture.list->topLevelItemCount() == 3 && GrpFileManagerTest::dirty(window)
                 && window.statusBar()->currentMessage().contains("1 deleted"),
             "Undo across save marks missing saved entry as deleted");
    fixture.history->redo();
    QVERIFY2(!GrpFileManagerTest::dirty(window), "Redo to saved contents restores clean state");

    fixture.list->setCurrentItem(fixture.list->topLevelItem(0));
    QVERIFY2(GrpFileManagerTest::replace(window, fixture.path("one/A.TXT")), "Replace selected entry");
    QVERIFY2(fixture.list->topLevelItem(0)->text(3) == "Replaced" && fixture.list->currentItem()->text(0) == "A.TXT",
             "Replace marks entry and retains current selection");
    fixture.history->undo();
    QVERIFY2(!GrpFileManagerTest::dirty(window) && fixture.list->topLevelItem(0)->text(3).isEmpty(),
             "Undo replacement clears marker");
    fixture.history->redo();
    QCOMPARE(fixture.list->topLevelItem(0)->text(3), QStringLiteral("Replaced"));
    fixture.history->undo();

    fixture.list->clearSelection();
    fixture.list->topLevelItem(0)->setSelected(true);
    fixture.list->topLevelItem(1)->setSelected(true);
    QTimer confirmation;
    QObject::connect(&confirmation, &QTimer::timeout, [&] {
        if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            dialog->button(QMessageBox::Yes)->click();
        }
    });
    confirmation.start(1);
    const auto beforeDeleteIndex = fixture.history->index();
    GrpFileManagerTest::remove(window);
    confirmation.stop();
    QVERIFY2(fixture.list->topLevelItemCount() == 2 && fixture.history->index() == beforeDeleteIndex + 1
                 && window.statusBar()->currentMessage().contains("2 deleted"),
             "Multi-file deletion is one undo step");
    fixture.history->undo();
    QVERIFY2(fixture.list->topLevelItemCount() == 4 && fixture.list->selectedItems().size() == 2
                 && fixture.list->currentItem()->text(0) == "A.TXT" && !GrpFileManagerTest::dirty(window),
             "Undo deletion restores entries, selection and clean state");
    fixture.history->redo();
    QCOMPARE(fixture.list->topLevelItemCount(), 2);
    fixture.history->undo();
}

void GrpFileManagerWindowTest::testBatchAppendAndContextMenu()
{
    GrpManagerFixture fixture;
    auto &window = fixture.window;
    fixture.createArchive();
    QStringList many;
    for (int i = 0; i < 80; ++i) {
        const auto filename = fixture.path(QString("two/F%1.TXT").arg(i));
        write(filename, "data");
        many.push_back(filename);
    }
    QVERIFY2(GrpFileManagerTest::append(window, many), "Append many files as one batch");
    QCOMPARE(fixture.list->topLevelItem(4)->text(3), QStringLiteral("Added"));
    fixture.history->undo();
    QVERIFY2(fixture.list->topLevelItemCount() == 4 && !GrpFileManagerTest::dirty(window),
             "One undo removes whole append batch");
    fixture.history->redo();
    QCOMPARE(fixture.list->topLevelItemCount(), 84);
    window.show();
    QApplication::processEvents();
    fixture.list->clearSelection();
    fixture.list->setCurrentItem(fixture.list->topLevelItem(30));
    fixture.list->topLevelItem(32)->setSelected(true);
    fixture.list->setColumnWidth(0, 1600);
    fixture.list->doItemsLayout();
    fixture.list->verticalScrollBar()->setValue(20);
    fixture.list->horizontalScrollBar()->setValue(10);
    const auto vertical = fixture.list->verticalScrollBar()->value();
    const auto horizontal = fixture.list->horizontalScrollBar()->value();
    const auto current = fixture.list->currentItem()->text(0);
    QVERIFY2(vertical > 0, "Scroll fixture has nonzero scroll position");
    QVERIFY2(horizontal > 0, "Scroll fixture has nonzero horizontal scroll position");
    QVERIFY2(GrpFileManagerTest::save(window), "Save large archive");
    QVERIFY2(fixture.list->currentItem()->text(0) == current && fixture.list->selectedItems().size() == 2
                 && fixture.list->verticalScrollBar()->value() == vertical
                 && fixture.list->horizontalScrollBar()->value() == horizontal,
             "Save preserves multi-selection and both scroll positions");
    // Replacement uses a single selection, and retains viewport position on undo.
    fixture.list->clearSelection();
    fixture.list->currentItem()->setSelected(true);
    QVERIFY2(GrpFileManagerTest::replace(window, fixture.path("two/A.TXT")), "Replace scrolled entry");
    QVERIFY2(fixture.list->currentItem()->text(0) == current && fixture.list->verticalScrollBar()->value() == vertical,
             "Replacement preserves scrolled view");
    fixture.history->undo();
    QVERIFY2(fixture.list->currentItem()->text(0) == current && fixture.list->verticalScrollBar()->value() == vertical
                 && !GrpFileManagerTest::dirty(window),
             "Undo restores scrolled view and saved contents");
    const auto index = fixture.history->index();
    QVERIFY2(choices({{"Skip", true}},
                     [&] {
                         return GrpFileManagerTest::append(window, {fixture.path("one/A.TXT")});
                     }),
             "Skip conflict");
    QVERIFY2(fixture.history->index() == index && fixture.history->canRedo(), "No-op append preserves redo history");
    QVERIFY2(GrpFileManagerTest::load(window, fixture.archive) && !fixture.history->canUndo()
                 && !fixture.history->canRedo(),
             "Opening an archive clears edit history");
    fixture.list->setCurrentItem(fixture.list->topLevelItem(0));
    fixture.list->topLevelItem(1)->setSelected(true);
    // This test checks menu actions and selection. Avoid Fusion painting shortcut
    // labels with the minimal platform's pixel-only font.
    struct MenuPaintFilter : QObject {
        bool eventFilter(QObject *object, QEvent *event) override
        {
            return event->type() == QEvent::Paint && qobject_cast<QMenu *>(object);
        }
    } menuPaintFilter;
    if (QApplication::platformName() == QStringLiteral("minimal")) {
        qApp->installEventFilter(&menuPaintFilter);
    }
    bool contextChecked = false;
    bool sharedActions = false;
    bool selectionPreserved = false;
    QTimer contextTimer;
    QObject::connect(&contextTimer, &QTimer::timeout, [&] {
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if (!menu) {
            return;
        }
        sharedActions =
            menu->actions().contains(fixture.extractAction) && menu->actions().contains(fixture.replaceAction);
        selectionPreserved = fixture.list->selectedItems().size() == 2 && fixture.extractAction->isEnabled()
                             && !fixture.replaceAction->isEnabled();
        contextChecked = true;
        menu->close();
    });
    contextTimer.start(1);
    QMetaObject::invokeMethod(fixture.list, "customContextMenuRequested", Qt::DirectConnection,
                              Q_ARG(QPoint, fixture.list->visualItemRect(fixture.list->topLevelItem(0)).center()));
    contextTimer.stop();
    qApp->removeEventFilter(&menuPaintFilter);
    QVERIFY2(contextChecked, "Context menu opened");
    QVERIFY2(sharedActions, "Context menu shares the main actions");
    QVERIFY2(selectionPreserved, "Right click preserves multi-selection and available actions");
    // Current row can differ from the sole selected row after Ctrl-selection.
    fixture.list->clearSelection();
    fixture.list->topLevelItem(1)->setSelected(true);
    QVERIFY2(fixture.replaceAction->isEnabled(), "Replace enabled for one selected entry");
    QVERIFY2(GrpFileManagerTest::replace(window, fixture.path("one/B.TXT")),
             "Replace selected rather than current entry");
    QVERIFY2(fixture.list->topLevelItem(0)->text(3).isEmpty() && fixture.list->topLevelItem(1)->text(3) == "Replaced",
             "Only the selected entry is replaced");
    QVERIFY2(fixture.saveAction->isEnabled(), "Editing enables shared Save action");
    fixture.saveAction->trigger();
    QVERIFY2(!fixture.saveAction->isEnabled() && members(fixture.archive)[1].second == "original",
             "Save action commits archive and updates state");
}

void GrpFileManagerWindowTest::testArchivePreviews()
{
    GrpManagerFixture fixture;
    auto &previews = fixture.window;
    QVERIFY2(GrpFileManagerTest::create(previews, fixture.path("preview.grp")), "Create preview archive");
    QByteArray art;
    QDataStream artStream(&art, QIODevice::WriteOnly);
    artStream.setByteOrder(QDataStream::LittleEndian);
    artStream << qint32(1) << qint32(129) << qint32(0) << qint32(128);
    for (int i = 0; i < 129; ++i) {
        artStream << qint16(1);
    }
    for (int i = 0; i < 129; ++i) {
        artStream << qint16(1);
    }
    for (int i = 0; i < 129; ++i) {
        artStream << quint32(0);
    }
    art.append(QByteArray(129, char(1)));
    write(fixture.path("TILES.ART"), art);
    write(fixture.path("BAD.ART"), "invalid");
    write(fixture.path("GAME.CON"), "// <b>plain text</b>\n");
    write(fixture.path("BIG.TXT"), QByteArray(300 * 1024, 'a'));
    QByteArray map;
    QDataStream mapStream(&map, QIODevice::WriteOnly);
    mapStream.setByteOrder(QDataStream::LittleEndian);
    mapStream << qint32(7) << qint32(100) << qint32(200) << qint32(300) << qint16(0) << qint16(-1) << qint16(0)
              << quint16(0) << quint16(0);
    write(fixture.path("TEST.MAP"), map);
    QVERIFY2(GrpFileManagerTest::append(previews,
                                        {fixture.path("GAME.CON"), fixture.path("TILES.ART"), fixture.path("BAD.ART"),
                                         fixture.path("BIG.TXT"), fixture.path("TEST.MAP")}),
             "Append preview fixtures");
    auto *previewList = fixture.list;
    auto *textPreview = previews.findChild<QPlainTextEdit *>("grpTextPreview");
    auto *info = previews.findChild<QLabel *>("grpPreviewInfo");
    auto *tiles = previews.findChild<QListWidget *>("grpArtPreview");
    auto *page = previews.findChild<QSpinBox *>();
    previewList->setCurrentItem(previewList->topLevelItem(0));
    QVERIFY2(textPreview->toPlainText() == "// <b>plain text</b>\n" && textPreview->isReadOnly(),
             "Plain read-only CON preview");
    previewList->setCurrentItem(previewList->topLevelItem(1));
    QVERIFY2(tiles->count() == 128 && page->maximum() == 2 && info->text().contains("Grayscale"),
             "Paged grayscale ART preview");
    QCOMPARE(tiles->item(0)->icon().pixmap(64, 64).toImage().pixelColor(0, 0), QColor(1, 1, 1));
    page->setValue(2);
    QVERIFY2(tiles->count() == 1 && tiles->item(0)->text().contains("128"), "Final ART page");
    QByteArray palette(768, char(0));
    palette[3] = 63;
    write(fixture.path("PALETTE.DAT"), palette);
    QVERIFY2(GrpFileManagerTest::append(previews, {fixture.path("PALETTE.DAT")}), "Append palette");
    previewList->setCurrentItem(previewList->topLevelItem(1));
    QVERIFY2(info->text().contains("Archive palette")
                 && tiles->item(0)->icon().pixmap(64, 64).toImage().pixelColor(0, 0) == QColor(255, 0, 0),
             "Archive palette colors");
    previewList->setCurrentItem(previewList->topLevelItem(2));
    QVERIFY2(info->text().contains("Unable to preview"), "Malformed ART preview is non-modal");
    previewList->setCurrentItem(previewList->topLevelItem(3));
    QVERIFY2(textPreview->toPlainText().size() == 256 * 1024 && info->text().contains("limited"),
             "Bounded text preview");
    previewList->setCurrentItem(previewList->topLevelItem(4));
    QVERIFY2(info->text().contains("MAP version 7") && info->text().contains("100, 200, 300"),
             "MAP information preview");
    bool opened = false;
    previews.openMapRequested = [&](const QString &name, const QByteArray &data) {
        opened = name == "TEST.MAP" && data == map;
    };
    previewList->itemDoubleClicked(previewList->topLevelItem(4), 0);
    QVERIFY2(opened, "Double-click opens current unsaved MAP contents");
    previewList->topLevelItem(0)->setSelected(true);
    QVERIFY2(info->text().contains("Select one") && textPreview->isHidden() && tiles->isHidden(),
             "Multi-selection clears preview");
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    GrpFileManagerWindowTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "grpfilemanager_test.moc"
