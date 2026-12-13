#pragma once

#include <QString>

namespace cat {

// Copia las etiquetas ID3v2/ID3v1 de `src` a `dst` (ambos MP3).
// `text`: todas las frames excepto la portada. `cover`: frames APIC.
// Conserva la versión ID3v2.3/2.4 del original.
bool copyTags(const QString &src, const QString &dst, bool text, bool cover,
              QString *error = nullptr);

} // namespace cat
