#pragma once

#include <QFile>
#include <QString>

// TagLib usa wchar_t* para los nombres de fichero en Windows y char* (bytes
// del sistema de ficheros) en el resto. El temporal vive hasta el final de la
// expresión completa y TagLib copia el nombre en el constructor.
#ifdef _WIN32
#define CAT_TAGLIB_FILENAME(qs) reinterpret_cast<const wchar_t *>((qs).utf16())
#else
#define CAT_TAGLIB_FILENAME(qs) QFile::encodeName(qs).constData()
#endif
