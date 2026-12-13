#include "OutputPlanner.h"

#include <QDir>
#include <QFileInfo>

namespace cat {

OutputPlanner::OutputPlanner(OutputSettings settings) : m_s(std::move(settings)) {}

QString OutputPlanner::key(const QString &path)
{
    const QString abs = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    return abs.toLower(); // sistemas de ficheros normalmente sin distinción de mayúsculas
#else
    return abs;
#endif
}

bool OutputPlanner::taken(const QString &path) const
{
    return m_taken.contains(key(path));
}

QString OutputPlanner::plan(const QString &input, const QString &baseDir, QString *skipReason)
{
    const QFileInfo fi(input);
    QString out;

    switch (m_s.destination) {
    case Destination::ReplaceOriginal:
        out = fi.absoluteFilePath();
        m_taken.insert(key(out));
        return out;

    case Destination::SameFolderWithSuffix:
        out = fi.absoluteDir().filePath(fi.completeBaseName() + m_s.suffix + QStringLiteral(".mp3"));
        break;

    case Destination::Folder: {
        QDir dir(m_s.folder);
        if (m_s.keepStructure && !baseDir.isEmpty()) {
            const QString rel = QDir(baseDir).relativeFilePath(fi.absolutePath());
            if (!rel.startsWith(QLatin1String("..")) && rel != QLatin1String("."))
                dir.setPath(dir.filePath(rel));
        }
        out = dir.filePath(fi.fileName());
        break;
    }
    }

    out = QDir::cleanPath(out);
    const bool sameAsInput = key(out) == key(input);
    const bool exists = QFileInfo::exists(out);

    // Choque con otra salida del mismo lote: siempre se renombra.
    bool mustRename = taken(out);

    if (!mustRename && exists) {
        switch (m_s.exists) {
        case ExistsPolicy::Overwrite:
            break;
        case ExistsPolicy::Skip:
            if (skipReason) *skipReason = QStringLiteral("Already exists");
            return {};
        case ExistsPolicy::Rename:
            mustRename = true;
            break;
        }
    }
    // Nunca reemplazamos el original salvo que se haya pedido expresamente.
    if (sameAsInput && !mustRename && m_s.exists != ExistsPolicy::Overwrite)
        mustRename = true;

    if (mustRename) {
        const QFileInfo o(out);
        const QString base = o.absoluteDir().filePath(o.completeBaseName());
        for (int n = 2;; ++n) {
            const QString candidate = QStringLiteral("%1 (%2).mp3").arg(base).arg(n);
            if (!QFileInfo::exists(candidate) && !taken(candidate)) {
                out = candidate;
                break;
            }
        }
    }

    m_taken.insert(key(out));
    return out;
}

} // namespace cat
