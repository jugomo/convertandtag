#include "MainWindow.h"

#include <QApplication>
#include <QFileOpenEvent>
#include <QIcon>
#include <QLocale>
#ifdef CAT_DEMO
#include <QTimer>
#endif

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

#ifdef CAT_DEMO
    // ConvertAndTag --screenshot out.png: fake songs and progress, save the window and quit.
    const int shotArg = app.arguments().indexOf(QStringLiteral("--screenshot"));
    if (shotArg > 0 && shotArg + 1 < app.arguments().size()) {
        const QString out = app.arguments().at(shotArg + 1);
        w.resize(1560, 600);
        w.showDemo();
        w.show();
        QTimer::singleShot(1500, &w, [&w, out] {
            const bool ok = w.grab().save(out);
            QApplication::exit(ok ? 0 : 1);
        });
        return app.exec();
    }
#endif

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
