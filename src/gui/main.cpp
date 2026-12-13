#include "MainWindow.h"

#include <QApplication>
#include <QFileOpenEvent>
#include <QIcon>
#include <QLocale>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("ConvertAndTag"));
    QApplication::setOrganizationName(QStringLiteral("ConvertAndTag"));
    QApplication::setOrganizationDomain(QStringLiteral("jugomo.com")); // preferencias: com.jugomo.*
    QApplication::setApplicationVersion(QStringLiteral(CAT_VERSION));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icon-256.png")));
    QApplication::setDesktopFileName(QStringLiteral("convertandtag"));

    // La interfaz está en inglés: números con formato inglés (44.1 kHz, 44,100 Hz).
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));

    MainWindow w;
    w.show();

    // macOS: ficheros soltados en el icono del Dock o "Abrir con…" del Finder.
    struct FileOpenFilter : QObject {
        MainWindow *window;
        explicit FileOpenFilter(MainWindow *w) : window(w) {}
        bool eventFilter(QObject *obj, QEvent *e) override
        {
            if (e->type() == QEvent::FileOpen) {
                window->addPaths({static_cast<QFileOpenEvent *>(e)->file()});
                return true;
            }
            return QObject::eventFilter(obj, e);
        }
    } fileOpenFilter(&w);
    app.installEventFilter(&fileOpenFilter);

    // Ficheros o carpetas pasados por línea de comandos.
    const QStringList args = app.arguments().mid(1);
    if (!args.isEmpty())
        w.addPaths(args);

    return app.exec();
}
