#include "mapproblemswindow.h"
#include "effectchannels.h"
#include "mapeditor.h"

#include <QAction>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QShortcut>
#include <QTreeWidget>
#include <QUndoStack>
#include <QVBoxLayout>

namespace {
enum Group { All, Errors, EffectWarnings, Multiplayer };
using Target = MapCheckResult::Target;

QString location(const MapCheckResult &item)
{
    switch (item.target) {
    case Target::Sector: return QString("Sector %1").arg(item.id);
    case Target::Wall: return QString("Line %1 (%2)").arg(item.id).arg(item.reversed ? "reverse" : "forward");
    case Target::Sprite: return QString("Sprite %1").arg(item.id);
    case Target::PlayerStart: return "Player start";
    case Target::Drawing: return "Drawing";
    case Target::Map: return "Map";
    }
    return {};
}
}

MapProblemsWindow::MapProblemsWindow(MapEditor *editor, QAction *check,
                                     std::function<void(const MapCheckResult &)> navigate, QWidget *parent)
    : QDialog(parent), m_editor(editor), m_summary(new QLabel(this)), m_filter(new QComboBox(this)),
      m_list(new QTreeWidget(this))
{
    setObjectName("MapProblemsWindow");
    setWindowTitle("Map Problems");
    setWindowModality(Qt::NonModal);
    resize(850, 420);
    auto *layout = new QVBoxLayout(this);
    m_summary->setWordWrap(true);
    layout->addWidget(m_summary);
    m_filter->addItems({"All problems", "Save errors", "Effect warnings", "Multiplayer warnings"});
    layout->addWidget(m_filter);
    m_list->setRootIsDecorated(false);
    m_list->setAlternatingRowColors(true);
    m_list->setWordWrap(true);
    m_list->setHeaderLabels({"Severity", "Category", "Object", "Description"});
    for (int column = 0; column < 3; ++column) {
        m_list->header()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    }
    layout->addWidget(m_list, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *refresh = buttons->addButton("Recheck (F4)", QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(refresh, &QPushButton::clicked, check, &QAction::trigger);
    connect(new QShortcut(check->shortcut(), this), &QShortcut::activated, check, &QAction::trigger);
    connect(m_filter, &QComboBox::currentIndexChanged, this, &MapProblemsWindow::applyFilter);
    connect(editor->undoStack(), &QUndoStack::indexChanged, this, &MapProblemsWindow::invalidate);
    const auto showIssue = [this, navigate](QTreeWidgetItem *row) {
        if (!m_list->isEnabled()) {
            return;
        }
        const auto issue = m_issues.at(m_list->indexOfTopLevelItem(row));
        if (issue.target == Target::Map) {
            return;
        }
        // Switching tools during a new drawing or drag would disrupt the edit.
        if (!m_editor->canAutosave() || (issue.target == Target::Drawing) != !m_editor->drawingPoints().empty()) {
            invalidate();
            return;
        }
        navigate(issue);
    };
    connect(m_list, &QTreeWidget::itemClicked, this, showIssue);
    connect(new QShortcut(Qt::Key_Return, m_list), &QShortcut::activated, this, [this, showIssue] {
        if (m_list->currentItem() && !m_list->currentItem()->isHidden()) {
            showIssue(m_list->currentItem());
        }
    });
}

void MapProblemsWindow::invalidate()
{
    m_list->setEnabled(false);
    m_summary->setText("Results are out of date. Press F4 to check again.");
}

void MapProblemsWindow::add(const MapCheckResult &issue, int group)
{
    const bool error = group == Errors;
    const auto category = error ? "Save" : group == EffectWarnings ? "Effects" : "Multiplayer";
    auto *row = new QTreeWidgetItem(m_list, {error ? "Error" : "Warning", category, location(issue), issue.message});
    row->setData(0, Qt::UserRole, group);
    row->setIcon(0, style()->standardIcon(error ? QStyle::SP_MessageBoxCritical : QStyle::SP_MessageBoxWarning));
    row->setToolTip(3, issue.message);
    if (issue.target == Target::Map) {
        row->setToolTip(2, "Map-wide finding with no location to select");
    }
    m_issues.push_back(issue);
}

void MapProblemsWindow::applyFilter()
{
    const int group = m_filter->currentIndex();
    for (int i = 0; i < m_list->topLevelItemCount(); ++i) {
        auto *row = m_list->topLevelItem(i);
        row->setHidden(group != All && row->data(0, Qt::UserRole).toInt() != group);
    }
}

void MapProblemsWindow::browse(MultiplayerTargets targets)
{
    m_list->clear();
    m_issues.clear();
    m_list->setEnabled(true);
    m_filter->setCurrentIndex(All);
    if (!m_editor->canAutosave()) {
        m_summary->setText("Finish the current edit before checking the map.");
    } else if (!m_editor->drawingPoints().empty()) {
        m_summary->setText("Check paused until the drawing is complete.");
        add({false, "Finish or cancel the current drawing before checking the map.", Target::Drawing}, Errors);
    } else {
        const auto &doc = m_editor->document();
        const auto report = checkMapProblems(doc, targets);
        for (const auto &error : report.errors) {
            add(error, Errors);
        }
        for (const auto &warning : EffectChannels::warnings(doc)) {
            add(warning, EffectWarnings);
        }
        for (const auto &warning : report.issues) {
            add(warning, Multiplayer);
        }
        QString summary = m_issues.empty() ? "No problems found."
            : QString("Save errors: %1    Warnings: %2    Warnings do not block saving.")
                .arg(report.errors.size()).arg(m_issues.size() - report.errors.size());
        if (!report.validation.valid && (targets.dukeMatch || targets.cooperative)) {
            summary += " Multiplayer checks require a valid map.";
        }
        m_summary->setText(summary + " " + report.summary);
    }
    show();
    raise();
    activateWindow();
}
