#pragma once
#include <QDialog>
class MapEditor;
class QCheckBox;
class QPushButton;
class QListWidget;
class QLineEdit;
class QLabel;
struct Prefab;

class PrefabLibrary : public QDialog
{
public:
    /** Create the local asset browser for a 2D map editor. */
    explicit PrefabLibrary(MapEditor *editor, QWidget *parent);
    /** Open or raise the non-modal library and refresh its contents. */
    void browse();
    /** Keep a pinned browser visible in 3D while restricting map edits to the 2D view. */
    void setMapViewActive(bool active);
    /** Save the current sector selection as a new named library entry. */
    void saveSelection();

private:
    void hideEvent(QHideEvent *event) override;
    void refresh();
    void filter();
    void insertPrefab();
    void contextMenu(QPoint position);
    void importPrefab();
    void store(const Prefab &asset, QString path = {});
    MapEditor *editor;
    QListWidget *list;
    QListWidget *categories;
    QCheckBox *keepOpen;
    bool mapViewActive = true;
    QPushButton *saveButton;
    QPushButton *insertButton;
    QLineEdit *search;
    QLabel *status;
    QString directory;
};
