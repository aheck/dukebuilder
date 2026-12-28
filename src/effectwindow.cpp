#include "mapeditor.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QAction>
#include <QDialog>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

QDialog *MapEditor::createEffectWindow(QWidget *parent, QAction *action)
{
    auto *dialog = new QDialog(parent);
    dialog->setObjectName("effectWindow");
    dialog->setWindowTitle("Create Effect");
    dialog->setWindowModality(Qt::NonModal);
    dialog->resize(360, 300);
    auto *layout = new QVBoxLayout(dialog);
    auto *kind = new QComboBox(dialog);
    kind->setObjectName("effectKind");
    kind->addItems({"Ceiling door", "Floor lift", "Two-way teleporter", "Light switch"});
    layout->addWidget(kind);
    auto *hint = new QLabel(dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto *form = new QFormLayout;
    layout->addLayout(form);
    auto *delay = new QSpinBox(dialog);
    delay->setRange(0, 32767);
    delay->setValue(200);
    delay->setSpecialValueText("Off");
    form->addRow("Auto-close (ticks)", delay);
    auto *firstAngle = new QSpinBox(dialog);
    auto *secondAngle = new QSpinBox(dialog);
    for (auto *angle : {firstAngle, secondAngle}) {
        angle->setRange(0, 359);
        angle->setSuffix("°");
        angle->setSingleStep(45);
    }
    secondAngle->setValue(180);
    form->addRow("First exit", firstAngle);
    form->addRow("Second exit", secondAngle);
    auto *shade = new QSpinBox(dialog);
    shade->setRange(-128, 127);
    shade->setValue(32);
    form->addRow("Off shade", shade);
    auto *wall = new QComboBox(dialog);
    form->addRow("Switch wall", wall);
    auto *summary = new QLabel(dialog);
    summary->setWordWrap(true);
    summary->setMinimumWidth(210);
    layout->addWidget(summary);
    layout->addStretch();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, dialog);
    layout->addWidget(buttons);
    auto *apply = buttons->button(QDialogButtonBox::Apply);
    apply->setObjectName("applyEffect");

    const auto refresh = [=, guard = QPointer<QDialog>(dialog)] {
        if (!guard || !dialog->isVisible()) {
            if (m_effectPreview.result) {
                m_effectPreview = {};
                viewport()->update();
            }
            return;
        }
        const auto effect = static_cast<Effects::Kind>(kind->currentIndex());
        const bool light = effect == Effects::Kind::LightSwitch;
        hint->setVisible(light);
        hint->setText("Select the room to light. Shift-click a second room to place the switch there.");
        form->setRowVisible(delay, effect == Effects::Kind::CeilingDoor);
        form->setRowVisible(firstAngle, effect == Effects::Kind::Teleporter);
        form->setRowVisible(secondAngle, effect == Effects::Kind::Teleporter);
        form->setRowVisible(shade, light);
        form->setRowVisible(wall, light);

        // A second selected sector hosts a remote switch. Keep the chosen wall
        // while changing shades, but discard it when the host changes.
        const QSignalBlocker block(wall);
        const auto previous = wall->currentData();
        wall->clear();
        if (light && !m_sectorSelectionOrder.empty() && m_sectorSelectionOrder.back() < m_document.sectors().size()) {
            for (auto id : m_document.sectors()[m_sectorSelectionOrder.back()].walls) {
                if (!m_document.walls()[id].isTwoSided()) {
                    wall->addItem(QString::number(id), int(id));
                }
            }
            const int index = wall->findData(previous);
            if (index >= 0) {
                wall->setCurrentIndex(index);
            }
        }
        if (m_mode != Mode::Sectors || m_floatingPaste) {
            m_effectPreview = {};
            m_effectPreview.description = "Finish placement and select sectors in Sectors mode (S).";
        } else {
            m_effectPreview = Effects::create(m_document, m_sectorSelectionOrder,
                {effect, delay->value(), firstAngle->value(), secondAngle->value(),
                 shade->value(), wall->currentData().toInt()});
        }
        summary->setText(m_effectPreview.description);
        apply->setEnabled(m_effectPreview.result.has_value());
        viewport()->update();
    };
    connect(action, &QAction::triggered, this, [=] {
        setMode(Mode::Sectors);
        dialog->show();
        refresh();
        dialog->raise();
        dialog->activateWindow();
    });
    connect(dialog, &QDialog::finished, this, refresh);
    connect(m_scene, &QGraphicsScene::selectionChanged, this, refresh);
    connect(&m_undoStack, &QUndoStack::indexChanged, this, refresh);
    connect(kind, &QComboBox::currentIndexChanged, this, refresh);
    connect(wall, &QComboBox::currentIndexChanged, this, refresh);
    for (auto *spin : {delay, firstAngle, secondAngle, shade}) {
        connect(spin, &QSpinBox::valueChanged, this, refresh);
    }
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(apply, &QPushButton::clicked, this, [=] {
        // A live edit can finish between preview and Apply. Require another
        // click if that changed what the user saw.
        auto shown = std::move(m_effectPreview);
        finishPendingEdit();
        refresh();
        if (!shown.result || !m_effectPreview.result || !(*shown.result == *m_effectPreview.result)) {
            return;
        }
        dialog->accept();
        applyEffect(std::move(*shown.result), "Create " + kind->currentText().toLower());
        setFocus();
    });
    return dialog;
}
