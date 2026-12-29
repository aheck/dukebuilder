#pragma once

#include "mapsave.h"
#include <QDialog>

class MapEditor;
class QComboBox;
class QLabel;
class QTreeWidget;

class MapProblemsWindow final : public QDialog
{
public:
    /** Create a reusable nonmodal report with editor navigation and an F4 refresh action. */
    MapProblemsWindow(MapEditor *editor, QAction *check, std::function<void(const MapCheckResult &)> navigate,
                      QWidget *parent);

    /** Check the current document and show the refreshed report without changing selection. */
    void browse(MultiplayerTargets targets);

    /** Disable navigation when edits or settings invalidate the reported object IDs. */
    void invalidate();

private:
    void applyFilter();
    void add(const MapCheckResult &issue, int group);

    MapEditor *m_editor;
    QLabel *m_summary;
    QComboBox *m_filter;
    QTreeWidget *m_list;
    std::vector<MapCheckResult> m_issues;
};
