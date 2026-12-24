#pragma once

#include <QApplication>
#include <QLoggingCategory>

static void configureGuiTestPlatform()
{
    if (QApplication::platformName() != QStringLiteral("minimal")) {
        return;
    }


    // Only ignore unsupported minimal plugin operations exercised by the tests.
    static const QtMessageHandler previous = qInstallMessageHandler(
        [](QtMsgType type, const QMessageLogContext &context, const QString &message) {
            if (type == QtWarningMsg &&
                (message == QStringLiteral("This plugin does not support propagateSizeHints()") ||
                 message == QStringLiteral("This plugin does not support raise()") ||
                 message == QStringLiteral("This plugin does not support grabbing the keyboard"))) {
                return;
            }
            previous(type, context, message);
        });
}
