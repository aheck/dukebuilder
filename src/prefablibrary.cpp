#include "prefablibrary.h"
#include "mapeditor.h"
#include "prefab.h"
#include <QComboBox>
#include <QCheckBox>
#include <QSettings>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTableWidget>
#include <QVBoxLayout>

namespace
{
constexpr auto prefabFilter = "DukeBuilder prefabs (*.dukeprefab)";
void warning(QWidget *parent, const QString &message)
{
    QMessageBox::warning(parent, "Prefab Library", message);
}

QDialogButtonBox *buttons(QDialog &dialog, const QString &caption)
{
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    box->button(QDialogButtonBox::Ok)->setText(caption);
    QObject::connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    return box;
}

bool editMetadata(QWidget *parent, Prefab &asset, const QStringList &categories)
{
    QDialog dialog(parent);
    dialog.setWindowTitle("Save as Prefab");
    auto *layout = new QFormLayout(&dialog);
    auto *thumbnail = new QLabel;
    thumbnail->setPixmap(
        QPixmap::fromImage(asset.thumbnail).scaled(144, 144, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    thumbnail->setAlignment(Qt::AlignCenter);
    layout->addRow(thumbnail);
    const auto &doc = asset.fragment;
    layout->addRow(new QLabel(QString("%1 sectors · %2 walls · %3 sprites · %4 channels")
                                  .arg(doc.sectors().size())
                                  .arg(doc.walls().size())
                                  .arg(doc.sprites().size())
                                  .arg(EffectChannels::analyze(doc).uses.size())));
    auto *name = new QLineEdit(asset.name);
    auto *category = new QComboBox;
    category->setEditable(true);
    category->addItems(categories);
    category->setCurrentText(asset.category);
    auto *description = new QLineEdit(asset.description);
    auto *keywords = new QLineEdit(asset.keywords);
    layout->addRow("Name", name);
    layout->addRow("Category", category);
    layout->addRow("Description", description);
    layout->addRow("Keywords", keywords);
    auto *box = buttons(dialog, "Save");
    layout->addRow(box);
    auto *save = box->button(QDialogButtonBox::Ok);
    save->setEnabled(!name->text().trimmed().isEmpty());
    QObject::connect(name, &QLineEdit::textChanged, save,
                     [save](const QString &text) { save->setEnabled(!text.trimmed().isEmpty()); });
    name->selectAll();
    if (!dialog.exec()) {
        return false;
    }
    asset.name = name->text().trimmed();
    asset.category = category->currentText().trimmed();
    asset.description = description->text().trimmed();
    asset.keywords = keywords->text().trimmed();
    return true;
}

bool chooseChannels(QWidget *parent, Prefab &asset, const MapDocument &destination,
                    const EffectChannels::Analysis &analysis, EffectChannels::Mapping &reserved)
{
    if (analysis.uses.empty()) {
        return true;
    }
    QDialog dialog(parent);
    dialog.setWindowTitle("Insert " + asset.name);
    auto *layout = new QVBoxLayout(&dialog);
    if (analysis.unknown) {
        layout->addWidget(
            new QLabel("Unrecognized tags will be preserved. Check custom effects after placement."));
    }
    const auto fresh = EffectChannels::fresh(analysis, destination);
    auto *mode = new QComboBox;
    mode->addItems({"Allocate fresh channels", "Preserve original channels", "Configure manually"});
    layout->addWidget(mode);
    auto *table = new QTableWidget(int(analysis.uses.size()), 3);
    table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked |
                           QAbstractItemView::AnyKeyPressed | QAbstractItemView::EditKeyPressed);
    table->setHorizontalHeaderLabels({"Original", "New", "Used by"});
    table->horizontalHeader()->setStretchLastSection(true);
    table->verticalHeader()->hide();
    layout->addWidget(table);
    int row = 0;
    for (const auto &[tag, uses] : analysis.uses) {
        auto label = uses.join(", ");
        if (asset.externalChannels.count(tag)) {
            label = "External link · " + label;
        }
        table->setItem(row, 0, new QTableWidgetItem(QString::number(tag)));
        table->setItem(row, 1, new QTableWidgetItem);
        table->setItem(row, 2, new QTableWidgetItem(label));
        table->item(row, 2)->setToolTip(label);
        for (int col : {0, 2}) {
            table->item(row, col)->setFlags(Qt::ItemIsEnabled);
        }
        ++row;
    }
    if (!asset.externalChannels.empty()) {
        layout->addWidget(
            new QLabel("Fresh channels disconnect links to the original map outside this selection."));
    }
    auto *hint = new QLabel;
    layout->addWidget(hint);
    auto *box = buttons(dialog, "Insert");
    layout->addWidget(box);
    const auto update = [=, &analysis, &fresh](int choice) {
        int i = 0;
        for (const auto &entry : analysis.uses) {
            auto *item = table->item(i++, 1);
            item->setText(QString::number(choice != 1 && fresh ? fresh->at(entry.first) : entry.first));
            item->setFlags(choice == 2 ? Qt::ItemIsEditable | Qt::ItemIsEnabled | Qt::ItemIsSelectable
                                       : Qt::ItemIsEnabled);
        }
        const bool exhausted = !fresh && choice == 0;
        box->button(QDialogButtonBox::Ok)->setEnabled(!exhausted);
        hint->setText(exhausted     ? "No free channel range. Choose manual or preserved channels."
                      : choice == 2 ? "Edit the New column. Keep multiswitch channels consecutive."
                      : choice == 1 ? "Matching channels can activate existing effects."
                                    : "Each group will receive an unused channel.");
    };
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, update);
    update(0);
    dialog.resize(600, 360);
    while (dialog.exec()) {
        if (mode->currentIndex() == 1) {
            return true;
        }
        if (mode->currentIndex() == 0 && fresh) {
            reserved = *fresh;
            EffectChannels::remap(asset.fragment, reserved);
            return true;
        }
        EffectChannels::Mapping manual;
        bool valid = true;
        int i = 0;
        for (const auto &[tag, uses] : analysis.uses) {
            int value = table->item(i++, 1)->text().toInt();
            if (value < 1 || value > 32767 ||
                (analysis.consecutive.count(tag) && manual.at(tag - 1) + 1 != value)) {
                valid = false;
                break;
            }
            manual[tag] = value;
        }
        if (valid) {
            EffectChannels::remap(asset.fragment, manual);
            return true;
        }
        warning(parent, "Use channels 1–32767 and keep multiswitch ranges consecutive.");
    }
    return false;
}
} // namespace

PrefabLibrary::PrefabLibrary(MapEditor *editor, QWidget *parent)
    : QDialog(parent), editor(editor),
      directory(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/prefabs")
{
    setObjectName("PrefabLibraryWindow");
    setWindowTitle("Prefab Library");
    setWindowModality(Qt::NonModal);
    resize(800, 600);
    const QSettings settings;
    restoreGeometry(settings.value("prefabs/geometry").toByteArray());

    auto *layout = new QVBoxLayout(this);
    auto *controls = new QHBoxLayout;
    search = new QLineEdit;
    search->setPlaceholderText("Search prefabs…");
    search->setClearButtonEnabled(true);
    search->setText(settings.value("prefabs/search").toString());
    saveButton = new QPushButton("Save selection…");
    controls->addWidget(search, 1);
    controls->addWidget(saveButton);
    layout->addLayout(controls);

    auto *browser = new QHBoxLayout;
    categories = new QListWidget;
    categories->setObjectName("prefabCategories");
    categories->setMaximumWidth(185);
    categories->setMinimumWidth(120);
    list = new QListWidget;
    list->setObjectName("prefabItems");
    list->setViewMode(QListView::IconMode);
    list->setMovement(QListView::Static);
    list->setResizeMode(QListView::Adjust);
    list->setIconSize({96, 96});
    list->setGridSize({124, 138});
    list->setWordWrap(true);
    list->setMinimumWidth(255);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    status = new QLabel;
    status->setWordWrap(true);
    browser->addWidget(categories);
    browser->addWidget(list, 1);
    layout->addLayout(browser, 1);
    layout->addWidget(status);

    auto *actions = new QHBoxLayout;
    auto *load = new QPushButton("Import…");
    keepOpen = new QCheckBox("Keep open after insertion");
    keepOpen->setChecked(settings.value("prefabs/keepOpen", false).toBool());
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    insertButton = buttons->addButton("Insert", QDialogButtonBox::ActionRole);
    insertButton->setObjectName("insertPrefab");
    insertButton->setEnabled(false);
    actions->addWidget(load);
    actions->addWidget(keepOpen);
    actions->addStretch();
    actions->addWidget(buttons);
    layout->addLayout(actions);
    for (auto *button : findChildren<QPushButton *>()) {
        button->setAutoDefault(false);
    }
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(insertButton, &QPushButton::clicked, this, &PrefabLibrary::insertPrefab);
    connect(list, &QListWidget::itemSelectionChanged, this, [this] {
        insertButton->setEnabled(mapViewActive && !list->selectedItems().isEmpty());
    });
    connect(saveButton, &QPushButton::clicked, this, &PrefabLibrary::saveSelection);
    connect(load, &QPushButton::clicked, this, &PrefabLibrary::importPrefab);
    connect(list, &QListWidget::itemActivated, this, &PrefabLibrary::insertPrefab);
    connect(list, &QWidget::customContextMenuRequested, this, &PrefabLibrary::contextMenu);
    connect(search, &QLineEdit::textChanged, this, &PrefabLibrary::filter);
    connect(categories, &QListWidget::currentRowChanged, this, &PrefabLibrary::filter);
}

void PrefabLibrary::setMapViewActive(bool active)
{
    mapViewActive = active;
    saveButton->setEnabled(active);
    insertButton->setEnabled(active && !list->selectedItems().isEmpty());
    if (!active && !keepOpen->isChecked()) {
        hide();
    }
    if (isVisible()) {
        status->setText(active ? "Double-click to place a prefab."
                               : "Return to 2D to place prefabs or save a selection.");
    }
}

void PrefabLibrary::browse()
{
    refresh();
    show();
    raise();
    activateWindow();
    search->setFocus();
    search->selectAll();
}

void PrefabLibrary::hideEvent(QHideEvent *event)
{
    QSettings settings;
    settings.setValue("prefabs/geometry", saveGeometry());
    settings.setValue("prefabs/search", search->text());
    settings.setValue("prefabs/keepOpen", keepOpen->isChecked());
    if (categories->currentItem()) {
        settings.setValue("prefabs/filter", categories->currentItem()->data(Qt::UserRole));
    }
    QDialog::hideEvent(event);
}

void PrefabLibrary::refresh()
{
    const auto previous = categories->currentItem() ? categories->currentItem()->data(Qt::UserRole)
                                                   : QSettings().value("prefabs/filter");
    const auto selected = list->currentItem() ? list->currentItem()->data(Qt::UserRole) : QVariant{};
    QSignalBlocker blocker(categories);
    categories->clear();
    QStringList names;
    list->clear();
    QStringList invalid;
    // Keep bundled examples in Qt resources so updates never overwrite personal assets.
    for (const auto &dir : {QDir(":/prefabs"), QDir(directory)}) {
        for (const auto &file : dir.entryList({"*.dukeprefab"}, QDir::Files | QDir::NoSymLinks)) {
            const auto path = dir.filePath(file);
            const bool builtIn = path.startsWith(":/");
            QString error;
            auto asset = Prefab::load(path, error, true);
            if (!asset) {
                invalid << file + " — " + error;
                continue;
            }
            if (!asset->category.isEmpty() && !names.contains(asset->category)) {
                names.append(asset->category);
            }
            auto *item = new QListWidgetItem(QIcon(QPixmap::fromImage(asset->thumbnail)), asset->name, list);
            item->setData(Qt::UserRole, path);
            item->setData(Qt::UserRole + 1, asset->category);
            item->setData(Qt::UserRole + 2, QStringList{asset->name, asset->category, asset->description,
                                                        asset->keywords, builtIn ? "built-in" : "personal"}
                                                .join(" "));
            item->setToolTip(
                (asset->name + (builtIn ? " (built-in)" : "") + "\n" + asset->description).toHtmlEscaped());
        }
    }
    list->sortItems();
    // Distinguish source filters from user categories with the same display name.
    const auto addFilter = [this, &previous](const QString &label, const QString &key) {
        auto *item = new QListWidgetItem(label, categories);
        item->setData(Qt::UserRole, key);
        if (key == previous.toString() || categories->count() == 1) {
            categories->setCurrentItem(item);
        }
    };
    addFilter("All prefabs", "all");
    addFilter("Built-in", "built-in");
    addFilter("Personal", "personal");
    names.sort(Qt::CaseInsensitive);
    for (const auto &name : names) {
        addFilter(name, "category/" + name);
    }
    for (int i = 0; i < list->count(); ++i) {
        if (list->item(i)->data(Qt::UserRole) == selected) {
            list->setCurrentRow(i);
            break;
        }
    }
    status->setText(invalid.isEmpty()
                        ? (list->count() ? "Double-click to place a prefab."
                                         : "Select sectors to save your first prefab.")
                        : QString("Skipped %1 invalid prefab(s). Hover for details.").arg(invalid.size()));
    if (!mapViewActive) {
        status->setText("Return to 2D to place prefabs or save a selection.");
    }
    status->setToolTip(invalid.join("\n"));
    filter();
}

void PrefabLibrary::filter()
{
    const auto *category = categories->currentItem();
    const auto key = category ? category->data(Qt::UserRole).toString() : QStringLiteral("all");
    for (int i = 0; i < list->count(); ++i) {
        auto *item = list->item(i);
        const bool builtIn = item->data(Qt::UserRole).toString().startsWith(":/");
        const bool matches = key == "all" || key == (builtIn ? "built-in" : "personal")
                             || key == "category/" + item->data(Qt::UserRole + 1).toString();
        item->setHidden(!matches || !item->data(Qt::UserRole + 2).toString().contains(
                                      search->text().trimmed(), Qt::CaseInsensitive));
        if (item->isHidden() && item->isSelected()) {
            item->setSelected(false);
        }
    }
}

void PrefabLibrary::store(const Prefab &asset, QString path)
{
    if (path.isEmpty()) {
        path = directory + "/" + asset.id.toString(QUuid::WithoutBraces) + ".dukeprefab";
    }
    QString error;
    if (!QDir().mkpath(directory) || !asset.save(path, error)) {
        warning(this, error.isEmpty() ? "Cannot create the prefab directory." : error);
        return;
    }
    search->clear();
    browse();
    categories->setCurrentRow(0);
    for (int i = 0; i < list->count(); ++i) {
        if (list->item(i)->data(Qt::UserRole).toString() == path) {
            list->setCurrentRow(i);
            list->scrollToItem(list->item(i));
            break;
        }
    }
}

void PrefabLibrary::saveSelection()
{
    MapDocument fragment;
    QString error;
    if (!editor->prefabSelection(fragment, error)) {
        warning(this, error);
        return;
    }
    Prefab asset;
    asset.capture(std::move(fragment), editor->document());
    QStringList choices;
    if (!categories->count()) {
        refresh();
    }
    for (int i = 0; i < categories->count(); ++i) {
        const auto *item = categories->item(i);
        if (item->data(Qt::UserRole).toString().startsWith("category/")) {
            choices << item->text();
        }
    }
    if (editMetadata(this, asset, choices)) {
        store(asset);
    }
}

void PrefabLibrary::insertPrefab()
{
    if (!mapViewActive || !list->currentItem() || list->currentItem()->isHidden()) {
        return;
    }
    QString error;
    auto asset = Prefab::load(list->currentItem()->data(Qt::UserRole).toString(), error);
    if (!asset || !editor->preparePrefabInsertion(error)) {
        warning(this, error);
        return;
    }
    EffectChannels::Mapping reserved;
    const auto analysis = EffectChannels::analyze(asset->fragment);
    if (chooseChannels(this, *asset, editor->document(), analysis, reserved)) {
        status->setText(analysis.unknown ? "Unrecognized tags preserved. Check custom effects."
                                         : "Double-click to place a prefab.");
        if (!keepOpen->isChecked()) {
            hide();
        }
        editor->window()->activateWindow();
        editor->beginFloatingPaste(std::move(asset->fragment), std::move(reserved));
        editor->moveSelection();
    }
}

void PrefabLibrary::importPrefab()
{
    const auto path = QFileDialog::getOpenFileName(this, "Import Prefab", {}, prefabFilter);
    if (path.isEmpty()) {
        return;
    }
    QString error;
    auto asset = Prefab::load(path, error);
    if (!asset) {
        warning(this, error);
        return;
    }
    // Never let an imported ID overwrite another library entry.
    if (QFile::exists(directory + "/" + asset->id.toString(QUuid::WithoutBraces) + ".dukeprefab")) {
        asset->id = QUuid::createUuid();
    }
    store(*asset);
}

void PrefabLibrary::contextMenu(QPoint position)
{
    auto *item = list->itemAt(position);
    if (!item) {
        return;
    }
    list->setCurrentItem(item);
    const auto path = item->data(Qt::UserRole).toString();
    QMenu menu(this);
    auto *insert = menu.addAction("Insert");
    const bool builtIn = path.startsWith(":/");
    auto *edit = menu.addAction(builtIn ? "Save a Copy…" : "Rename / Edit details…");
    auto *replace = menu.addAction("Replace from Selection…");
    auto *exportAction = menu.addAction("Export…");
    auto *remove = menu.addAction("Delete…");
    insert->setEnabled(mapViewActive);
    replace->setEnabled(mapViewActive);
    replace->setVisible(!builtIn);
    remove->setVisible(!builtIn);
    auto *choice = menu.exec(list->viewport()->mapToGlobal(position));
    if (!choice) {
        return;
    }
    if (choice == insert) {
        insertPrefab();
        return;
    }
    QString error;
    auto asset = Prefab::load(path, error);
    if (!asset) {
        warning(this, error);
        return;
    }
    if (choice == edit) {
        if (builtIn) {
            asset->id = QUuid::createUuid();
            asset->name += " (copy)";
        }
        if (editMetadata(this, *asset, {})) {
            store(*asset, builtIn ? QString{} : path);
        }
    } else if (choice == replace) {
        MapDocument fragment;
        if (!editor->prefabSelection(fragment, error)) {
            warning(this, error);
        } else if (QMessageBox::question(this, "Replace Prefab",
                                         "Replace the geometry of " + asset->name + "?") ==
                   QMessageBox::Yes) {
            asset->capture(std::move(fragment), editor->document());
            store(*asset, path);
        }
    } else if (choice == exportAction) {
        auto filename = asset->name;
        filename.replace(QRegularExpression(R"([\\/:*?"<>|])"), "_");
        auto output =
            QFileDialog::getSaveFileName(this, "Export Prefab", filename + ".dukeprefab", prefabFilter);
        if (!output.isEmpty()) {
            if (!output.endsWith(".dukeprefab", Qt::CaseInsensitive)) {
                output += ".dukeprefab";
                if (QFile::exists(output) &&
                    QMessageBox::question(this, "Export Prefab", "Overwrite " + output + "?") !=
                        QMessageBox::Yes) {
                    return;
                }
            }
            if (!asset->save(output, error)) {
                warning(this, error);
            }
        }
    } else if (choice == remove && QMessageBox::question(this, "Delete Prefab",
                                                         "Delete " + asset->name + "?") == QMessageBox::Yes) {
        if (!QFile::remove(path)) {
            warning(this, "Cannot delete this prefab.");
        }
        refresh();
    }
}
