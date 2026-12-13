#include "TagCopier.h"
#include "TagLibCompat.h"

#include <attachedpictureframe.h>
#include <id3v1tag.h>
#include <id3v2frame.h>
#include <id3v2framefactory.h>
#include <id3v2header.h>
#include <id3v2tag.h>
#include <mpegfile.h>

#include <memory>

namespace cat {

using namespace TagLib;

// Frames que describen el flujo de audio original y dejan de ser válidas
// tras recodificar.
static bool isStreamDependentFrame(const ByteVector &id)
{
    return id == "MLLT" || id == "SEEK" || id == "ASPI" || id == "ETCO" || id == "SYTC";
}

bool copyTags(const QString &src, const QString &dst, bool text, bool cover, QString *error)
{
    if (!text && !cover)
        return true;

    MPEG::File in(CAT_TAGLIB_FILENAME(src), false);
    if (!in.isValid()) {
        if (error) *error = QStringLiteral("Could not read the original's tags");
        return false;
    }
    MPEG::File out(CAT_TAGLIB_FILENAME(dst), false);
    if (!out.isValid()) {
        if (error) *error = QStringLiteral("Could not open the converted MP3 to write tags");
        return false;
    }

    int tags = 0;
    ID3v2::Version version = ID3v2::v4;

    if (in.hasID3v2Tag()) {
        ID3v2::Tag *srcTag = in.ID3v2Tag();
        if (srcTag->header()->majorVersion() <= 3)
            version = ID3v2::v3; // 2.2 y 2.3 se guardan como 2.3 (más compatible)

        ID3v2::Tag *dstTag = out.ID3v2Tag(true);
        ID3v2::Header v4Header;
        v4Header.setMajorVersion(4);

        // Copiamos la lista porque no queremos depender del orden interno.
        const ID3v2::FrameList frames = srcTag->frameList();
        for (ID3v2::Frame *frame : frames) {
            const ByteVector id = frame->frameID();
            const bool isPicture = (id == "APIC");
            if (isPicture ? !cover : !text)
                continue;
            if (isStreamDependentFrame(id))
                continue;

            // TagLib no permite clonar frames: la serializamos como 2.4 y la
            // volvemos a construir con la fábrica.
            frame->header()->setVersion(4);
            const ByteVector data = frame->render();
            ID3v2::Frame *copy =
                ID3v2::FrameFactory::instance()->createFrame(data, &v4Header);
            if (copy)
                dstTag->addFrame(copy);
        }
        if (!dstTag->frameList().isEmpty())
            tags |= MPEG::File::ID3v2;
    }

    if (text && in.hasID3v1Tag()) {
        Tag::duplicate(in.ID3v1Tag(), out.ID3v1Tag(true), true);
        tags |= MPEG::File::ID3v1;
        // Si el original sólo tenía ID3v1, añadimos también ID3v2 para los
        // reproductores modernos.
        if (!(tags & MPEG::File::ID3v2)) {
            Tag::duplicate(in.ID3v1Tag(), out.ID3v2Tag(true), true);
            tags |= MPEG::File::ID3v2;
        }
    }

    if (tags == 0)
        return true; // el original no tenía etiquetas

    if (!out.save(tags, File::StripOthers, version, File::DoNotDuplicate)) {
        if (error) *error = QStringLiteral("Could not save the tags");
        return false;
    }
    return true;
}

} // namespace cat
