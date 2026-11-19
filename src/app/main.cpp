#include "localization/localization.h"
#include "main_window/main_window.h"

#include <qmmana/version.h>

#include <QApplication>
#include <QIcon>
#include <QString>

int main(int argc, char* argv[])
{
    // Let file and print dialogs use the application's language.
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication application(argc, argv);
    QApplication::setApplicationName(QStringLiteral("qMMANA"));
    QApplication::setApplicationVersion(QString::fromLatin1(qmmana::version));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/app/qmmana.png")));
    qmmana::ui::load_interface_language();

    qmmana::ui::MainWindow window;
    window.show();
    return application.exec();
}
