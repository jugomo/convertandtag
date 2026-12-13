#pragma once

#include <QSet>
#include <QString>

namespace cat {

enum class Destination { Folder, SameFolderWithSuffix, ReplaceOriginal };
enum class ExistsPolicy { Overwrite, Skip, Rename };

struct OutputSettings {
    Destination destination = Destination::Folder;
    QString folder;                 // Destination::Folder
    bool keepStructure = true;      // Destination::Folder: replica subcarpetas
    QString suffix = QStringLiteral("_conv"); // Destination::SameFolderWithSuffix
    ExistsPolicy exists = ExistsPolicy::Rename;
};

// Decide la ruta de salida de cada fichero de un lote, evitando que dos
// entradas acaben en la misma salida.
class OutputPlanner {
public:
    explicit OutputPlanner(OutputSettings settings);

    // `baseDir`: carpeta desde la que se añadió el fichero (para replicar la
    // estructura). Devuelve una ruta vacía si hay que omitir el fichero.
    QString plan(const QString &input, const QString &baseDir, QString *skipReason = nullptr);

private:
    static QString key(const QString &path);
    bool taken(const QString &path) const;

    OutputSettings m_s;
    QSet<QString> m_taken;
};

} // namespace cat
