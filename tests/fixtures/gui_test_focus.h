#pragma once

#include <QApplication>

// Native activation requests are unreliable on headless Windows runners.
// Set Qt's active window before sending input, leaving focus changes between
// widgets to the application. The newer API requests native activation.
inline void activateGuiTestWindow(QWidget *window)
{
    QApplication::processEvents();
    QT_WARNING_PUSH
    QT_WARNING_DISABLE_DEPRECATED
    QApplication::setActiveWindow(window);
    QT_WARNING_POP
}
