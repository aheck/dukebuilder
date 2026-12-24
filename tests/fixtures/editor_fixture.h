#pragma once

#include "mapeditor.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <optional>

// Each GUI test owns its view and sends input through the same viewport as a user.
struct EditorFixture {
    MapEditor editor;

    explicit EditorFixture(std::optional<int> gridSize = std::nullopt)
    {
        editor.resize(1000, 800);
        editor.show();
        editor.setZoomPercent(200);
        if (gridSize) {
            editor.setGridSize(*gridSize);
        }
    }

    void loadRoom(const MapDocument &source, MapEditor::Mode mode, QPointF center = {512, 512})
    {
        editor.recoverDocument(source, {});
        editor.setMode(mode);
        editor.centerOn(center);
    }

    void click(QPointF point, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        sendClick(point, Qt::LeftButton, modifiers);
    }

    void rightClick(QPointF point)
    {
        sendClick(point, Qt::RightButton, Qt::NoModifier);
    }

    void drag(QPointF from, QPointF to)
    {
        const QPoint start = editor.mapFromScene(from), end = editor.mapFromScene(to);
        QMouseEvent press(QEvent::MouseButtonPress, start, editor.viewport()->mapToGlobal(start), Qt::RightButton,
                          Qt::RightButton, Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &press);
        QMouseEvent move(QEvent::MouseMove, end, editor.viewport()->mapToGlobal(end), Qt::NoButton, Qt::RightButton,
                         Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &move);
        QMouseEvent release(QEvent::MouseButtonRelease, end, editor.viewport()->mapToGlobal(end), Qt::RightButton,
                            Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &release);
    }

    void hover(QPointF point, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        const QPoint local = editor.mapFromScene(point);
        QMouseEvent event(QEvent::MouseMove, local, editor.viewport()->mapToGlobal(local), Qt::NoButton, Qt::NoButton,
                          modifiers);
        QApplication::sendEvent(editor.viewport(), &event);
    }

    void key(int code)
    {
        QKeyEvent event(QEvent::KeyPress, code, Qt::NoModifier);
        QApplication::sendEvent(&editor, &event);
    }

private:
    void sendClick(QPointF point, Qt::MouseButton button, Qt::KeyboardModifiers modifiers)
    {
        const QPoint local = editor.mapFromScene(point);
        const QPoint global = editor.viewport()->mapToGlobal(local);
        QMouseEvent press(QEvent::MouseButtonPress, local, global, button, button, modifiers);
        QApplication::sendEvent(editor.viewport(), &press);
        QMouseEvent release(QEvent::MouseButtonRelease, local, global, button, Qt::NoButton, modifiers);
        QApplication::sendEvent(editor.viewport(), &release);
    }
};
