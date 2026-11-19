#include <gtest/gtest.h>

#include <QApplication>
#include <QByteArray>
#include <QSettings>
#include <QTemporaryDir>

#include <cstdio>

int main(int argc, char* argv[])
{
    // Discovery also constructs QApplication. Keep it usable without a display
    // while allowing the developer to select another platform explicitly.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
    {
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    }
    ::testing::InitGoogleTest(&argc, argv);
    QApplication application(argc, argv);
    application.setQuitOnLastWindowClosed(false);

    QTemporaryDir settings_directory;
    if (!settings_directory.isValid())
    {
        std::fputs("Could not create temporary Qt settings directory.\n", stderr);
        return 1;
    }

    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_directory.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings_directory.path());
    return RUN_ALL_TESTS();
}
