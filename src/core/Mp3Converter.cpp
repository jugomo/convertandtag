#include "Mp3Converter.h"
#include "TagCopier.h"
#include "TagLibCompat.h"

#include <QFile>
#include <QFileInfo>

#include <mpg123.h>
#include <soxr.h>
#include <lame/lame.h>

#include <id3v2header.h>
#include <id3v2tag.h>
#include <mpegfile.h>
#include <mpegproperties.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <vector>

#if MPG123_API_VERSION < 48
#error "Se necesita libmpg123 >= 1.32"
#endif

namespace cat {

namespace {

// Estas librerías no son del todo seguras entre hilos:
//  - libsoxr comparte tablas FFT globales sin protección (fft4g: makewt/makect).
//  - mpg123_new() inicializa tablas globales del decodificador en el primer
//    uso; llamadas simultáneas corrompen memoria (comprobado en 1.33).
//  - lame_init() rellena tablas estáticas.
// Serializamos esas llamadas para poder convertir varios ficheros en paralelo.
std::mutex &soxrMutex() { static std::mutex m; return m; }
std::mutex &lameInitMutex() { static std::mutex m; return m; }
std::mutex &mpg123Mutex() { static std::mutex m; return m; }

// --- RAII ----------------------------------------------------------------

struct Mpg123Handle {
    mpg123_handle *h = nullptr;
    ~Mpg123Handle()
    {
        if (h) {
            mpg123_close(h);
            std::lock_guard<std::mutex> lock(mpg123Mutex());
            mpg123_delete(h);
        }
    }
};
struct SoxrHandle {
    soxr_t s = nullptr;
    ~SoxrHandle()
    {
        if (s) {
            std::lock_guard<std::mutex> lock(soxrMutex());
            soxr_delete(s);
        }
    }
};
struct LameHandle {
    lame_global_flags *gf = nullptr;
    ~LameHandle() { if (gf) lame_close(gf); }
};

// --- E/S de mpg123 sobre QFile (rutas Unicode en todas las plataformas) ---

int qfileRead(void *handle, void *buf, size_t size, size_t *got)
{
    auto *f = static_cast<QFile *>(handle);
    const qint64 n = f->read(static_cast<char *>(buf), static_cast<qint64>(size));
    if (n < 0) { *got = 0; return -1; }
    *got = static_cast<size_t>(n);
    return 0;
}

int64_t qfileSeek(void *handle, int64_t offset, int whence)
{
    auto *f = static_cast<QFile *>(handle);
    qint64 pos = offset;
    if (whence == SEEK_CUR) pos += f->pos();
    else if (whence == SEEK_END) pos += f->size();
    if (pos < 0 || !f->seek(pos)) return -1;
    return pos;
}

void ensureMpg123Init()
{
    static std::once_flag once;
    std::call_once(once, [] { mpg123_init(); });
}

class Pipeline {
public:
    Pipeline(const ConvertOptions &opt, QFile &out) : m_opt(opt), m_out(out) {}

    QString error;
    QStringList warnings;

    bool initialized() const { return m_lame.gf != nullptr; }

    bool init(long inRate, int inChannels)
    {
        m_inRate = inRate;
        m_inChannels = inChannels;
        m_outChannels = (m_opt.channels == ChannelMode::Mono) ? 1 : inChannels;
        m_outRate = m_opt.sampleRate > 0 ? m_opt.sampleRate : int(inRate);

        if (m_outRate != m_inRate) {
            soxr_error_t err = nullptr;
            const soxr_io_spec_t io = soxr_io_spec(SOXR_FLOAT32_I, SOXR_FLOAT32_I);
            const soxr_quality_spec_t q = soxr_quality_spec(SOXR_VHQ, 0);
            std::lock_guard<std::mutex> lock(soxrMutex());
            m_soxr.s = soxr_create(double(m_inRate), double(m_outRate),
                                   unsigned(m_outChannels), &err, &io, &q, nullptr);
            if (!m_soxr.s || err) {
                error = QStringLiteral("Could not create the resampler: %1")
                            .arg(QString::fromUtf8(err ? err : "?"));
                return false;
            }
        }

        std::lock_guard<std::mutex> lameLock(lameInitMutex());
        lame_global_flags *gf = lame_init();
        m_lame.gf = gf;
        if (!gf) { error = QStringLiteral("Could not initialize LAME"); return false; }

        lame_set_in_samplerate(gf, m_outRate);
        lame_set_out_samplerate(gf, m_outRate);
        lame_set_num_channels(gf, m_outChannels);
        lame_set_mode(gf, m_outChannels == 1 ? MONO : JOINT_STEREO);
        lame_set_quality(gf, std::clamp(m_opt.encoderQuality, 0, 9));
        lame_set_write_id3tag_automatic(gf, 0); // las etiquetas las pone TagCopier
        lame_set_bWriteVbrTag(gf, 1);           // cabecera Xing/LAME (duración, gapless)

        int minK = 0, maxK = 0;
        validBitrateRange(m_outRate, &minK, &maxK);
        const int wanted = std::clamp(m_opt.bitrate, minK, maxK);
        if ((m_opt.mode != BitrateMode::VBR) && wanted != m_opt.bitrate)
            warnings << QStringLiteral("At %1 Hz the bitrate must be between %2 and %3 kbps; using %4 kbps")
                            .arg(m_outRate).arg(minK).arg(maxK).arg(wanted);

        switch (m_opt.mode) {
        case BitrateMode::CBR:
            lame_set_VBR(gf, vbr_off);
            lame_set_brate(gf, wanted);
            break;
        case BitrateMode::VBR:
            lame_set_VBR(gf, vbr_default);
            lame_set_VBR_quality(gf, float(std::clamp(m_opt.vbrQuality, 0, 9)));
            break;
        case BitrateMode::ABR:
            lame_set_VBR(gf, vbr_abr);
            lame_set_VBR_mean_bitrate_kbps(gf, wanted);
            break;
        }

        if (lame_init_params(gf) < 0) {
            error = QStringLiteral("LAME rejected the settings (%1 Hz, %2 kbps)")
                        .arg(m_outRate).arg(wanted);
            return false;
        }
        return true;
    }

    bool sameFormat(long rate, int channels) const
    {
        return rate == m_inRate && channels == m_inChannels;
    }

    // Bloque de PCM float intercalado con m_inChannels canales.
    bool push(const float *pcm, size_t frames)
    {
        if (frames == 0) return true;

        if (m_inChannels == 2 && m_outChannels == 1) {
            m_mix.resize(frames);
            for (size_t i = 0; i < frames; ++i)
                m_mix[i] = 0.5f * (pcm[2 * i] + pcm[2 * i + 1]);
            pcm = m_mix.data();
        }

        if (!m_soxr.s)
            return encode(pcm, frames);

        const double ratio = double(m_outRate) / double(m_inRate);
        const size_t cap = size_t(std::ceil(frames * ratio)) + 1024;
        m_resampled.resize(cap * m_outChannels);

        size_t remaining = frames;
        const float *in = pcm;
        for (int guard = 0; guard < 64; ++guard) {
            size_t idone = 0, odone = 0;
            soxr_error_t err;
            {
                std::lock_guard<std::mutex> lock(soxrMutex());
                err = soxr_process(m_soxr.s, in, remaining, &idone,
                                   m_resampled.data(), cap, &odone);
            }
            if (err) { error = QStringLiteral("Resampling error: %1").arg(QString::fromUtf8(err)); return false; }
            if (!encode(m_resampled.data(), odone)) return false;
            in += idone * m_outChannels;
            remaining -= idone;
            if (remaining == 0 && odone < cap) return true;
        }
        error = QStringLiteral("The resampler is not making progress");
        return false;
    }

    bool finish()
    {
        if (m_soxr.s) {
            m_resampled.resize(8192 * m_outChannels);
            for (int guard = 0; guard < 1000; ++guard) {
                size_t odone = 0;
                soxr_error_t err;
                {
                    std::lock_guard<std::mutex> lock(soxrMutex());
                    err = soxr_process(m_soxr.s, nullptr, 0, nullptr,
                                       m_resampled.data(), 8192, &odone);
                }
                if (err) { error = QString::fromUtf8(err); return false; }
                if (odone == 0) break;
                if (!encode(m_resampled.data(), odone)) return false;
            }
        }

        m_mp3.resize(7200 * 2);
        const int n = lame_encode_flush(m_lame.gf, m_mp3.data(), int(m_mp3.size()));
        if (n < 0) { error = QStringLiteral("Error finishing the encoding (%1)").arg(n); return false; }
        if (!write(m_mp3.data(), size_t(n))) return false;

        // Cabecera Xing/LAME definitiva sobre el primer frame.
        const size_t tagSize = lame_get_lametag_frame(m_lame.gf, nullptr, 0);
        if (tagSize > 0) {
            std::vector<unsigned char> tag(tagSize);
            if (lame_get_lametag_frame(m_lame.gf, tag.data(), tag.size()) == tagSize) {
                const qint64 end = m_out.pos();
                if (!m_out.seek(0) || !write(tag.data(), tag.size()) || !m_out.seek(end)) return false;
            }
        }
        return true;
    }

private:
    bool encode(const float *pcm, size_t frames)
    {
        size_t offset = 0;
        while (offset < frames) {
            const size_t n = std::min<size_t>(frames - offset, 65536);
            m_mp3.resize(n + n / 4 + 7200);
            const float *p = pcm + offset * m_outChannels;
            int bytes;
            if (m_outChannels == 2)
                bytes = lame_encode_buffer_interleaved_ieee_float(m_lame.gf, p, int(n),
                                                                  m_mp3.data(), int(m_mp3.size()));
            else
                bytes = lame_encode_buffer_ieee_float(m_lame.gf, p, p, int(n),
                                                      m_mp3.data(), int(m_mp3.size()));
            if (bytes < 0) { error = QStringLiteral("LAME encoding error (%1)").arg(bytes); return false; }
            if (!write(m_mp3.data(), size_t(bytes))) return false;
            offset += n;
        }
        return true;
    }

    bool write(const unsigned char *data, size_t size)
    {
        if (size == 0) return true;
        if (m_out.write(reinterpret_cast<const char *>(data), qint64(size)) != qint64(size)) {
            error = QStringLiteral("Could not write the output file: %1").arg(m_out.errorString());
            return false;
        }
        return true;
    }

    const ConvertOptions &m_opt;
    QFile &m_out;
    SoxrHandle m_soxr;
    LameHandle m_lame;
    long m_inRate = 0;
    int m_inChannels = 0;
    int m_outRate = 0;
    int m_outChannels = 0;
    std::vector<float> m_mix, m_resampled;
    std::vector<unsigned char> m_mp3;
};

} // namespace

void validBitrateRange(int sampleRate, int *minKbps, int *maxKbps)
{
    if (sampleRate >= 32000)      { *minKbps = 32; *maxKbps = 320; } // MPEG-1
    else if (sampleRate >= 16000) { *minKbps = 8;  *maxKbps = 160; } // MPEG-2
    else                          { *minKbps = 8;  *maxKbps = 64;  } // MPEG-2.5
}

ConvertResult convertFile(const QString &input, const QString &output,
                          const ConvertOptions &opt, const ProgressFn &progress,
                          const std::atomic_bool *cancel)
{
    ConvertResult res;
    ensureMpg123Init();

    QFile in(input);
    if (!in.open(QIODevice::ReadOnly)) {
        res.error = QStringLiteral("Could not open: %1").arg(in.errorString());
        return res;
    }
    const qint64 totalBytes = std::max<qint64>(1, in.size());

    const QString tmpPath = output + QStringLiteral(".part");
    QFile out(tmpPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        res.error = QStringLiteral("Could not create the output file: %1").arg(out.errorString());
        return res;
    }
    auto fail = [&](const QString &msg) {
        out.close();
        QFile::remove(tmpPath);
        res.ok = false;
        res.error = msg;
        return res;
    };

    // --- Decodificador ---
    Mpg123Handle dec;
    int err = MPG123_OK;
    {
        std::lock_guard<std::mutex> lock(mpg123Mutex());
        dec.h = mpg123_new(nullptr, &err);
    }
    if (!dec.h) return fail(QStringLiteral("Could not initialize mpg123"));
    mpg123_param(dec.h, MPG123_ADD_FLAGS, MPG123_QUIET | MPG123_GAPLESS, 0.0);

    // Salida en float; si la librería no la soporta, 16 bits con conversión.
    bool useFloat = true;
    {
        const long *rates = nullptr;
        size_t count = 0;
        mpg123_rates(&rates, &count);
        mpg123_format_none(dec.h);
        for (size_t i = 0; i < count && useFloat; ++i)
            useFloat = mpg123_format(dec.h, rates[i], MPG123_MONO | MPG123_STEREO,
                                     MPG123_ENC_FLOAT_32) == MPG123_OK;
        if (!useFloat) {
            mpg123_format_none(dec.h);
            for (size_t i = 0; i < count; ++i)
                mpg123_format(dec.h, rates[i], MPG123_MONO | MPG123_STEREO, MPG123_ENC_SIGNED_16);
        }
    }

    mpg123_reader64(dec.h, qfileRead, qfileSeek, nullptr);
#if MPG123_API_VERSION >= 49
    err = mpg123_open_handle64(dec.h, &in);
#else
    err = mpg123_open_handle(dec.h, &in);
#endif
    if (err != MPG123_OK)
        return fail(QStringLiteral("Not a valid MP3: %1").arg(QString::fromUtf8(mpg123_strerror(dec.h))));

    Pipeline pipe(opt, out);
    std::vector<unsigned char> buf(1152 * 2 * sizeof(float) * 32);
    std::vector<float> conv;
    int lastPermille = -1;

    for (;;) {
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            ConvertResult cancelled = fail(QStringLiteral("Cancelled"));
            cancelled.cancelled = true;
            return cancelled;
        }

        size_t done = 0;
        const int r = mpg123_read(dec.h, buf.data(), buf.size(), &done);

        if (r == MPG123_NEW_FORMAT) {
            long rate = 0;
            int channels = 0, enc = 0;
            mpg123_getformat(dec.h, &rate, &channels, &enc);
            if (!pipe.initialized()) {
                if (!pipe.init(rate, channels)) return fail(pipe.error);
            } else if (!pipe.sameFormat(rate, channels)) {
                return fail(QStringLiteral("The MP3 changes format mid-file (%1 Hz, %2 channels)")
                                .arg(rate).arg(channels));
            }
        }

        if (done > 0) {
            if (!pipe.initialized())
                return fail(QStringLiteral("Audio data with no known format"));
            size_t frames;
            const float *pcm;
            int channels = 0;
            long rate = 0;
            int enc = 0;
            mpg123_getformat(dec.h, &rate, &channels, &enc);
            if (useFloat) {
                pcm = reinterpret_cast<const float *>(buf.data());
                frames = done / (sizeof(float) * size_t(channels));
            } else {
                const auto *s16 = reinterpret_cast<const int16_t *>(buf.data());
                const size_t samples = done / sizeof(int16_t);
                conv.resize(samples);
                for (size_t i = 0; i < samples; ++i) conv[i] = s16[i] / 32768.0f;
                pcm = conv.data();
                frames = samples / size_t(channels);
            }
            if (!pipe.push(pcm, frames)) return fail(pipe.error);
        }

        if (r == MPG123_DONE) break;
        if (r == MPG123_ERR)
            return fail(QStringLiteral("Decoding error: %1").arg(QString::fromUtf8(mpg123_strerror(dec.h))));
        if (r == MPG123_NEED_MORE) break; // no debería pasar con lector propio

        if (progress) {
            const int permille = int(900 * in.pos() / totalBytes);
            if (permille != lastPermille) {
                lastPermille = permille;
                progress(permille / 1000.0);
            }
        }
    }

    if (!pipe.initialized())
        return fail(QStringLiteral("No MP3 audio found in the file"));
    if (!pipe.finish())
        return fail(pipe.error);

    out.close();
    if (out.error() != QFileDevice::NoError)
        return fail(QStringLiteral("Error closing the output: %1").arg(out.errorString()));

    // Cerramos el original antes de copiar etiquetas / reemplazarlo.
    mpg123_close(dec.h);
    in.close();

    if (progress) progress(0.95);

    res.warnings = pipe.warnings;
    if (opt.copyTags || opt.copyCover) {
        QString tagErr;
        if (!copyTags(input, tmpPath, opt.copyTags, opt.copyCover, &tagErr))
            res.warnings << tagErr;
    }

    if (QFileInfo::exists(output) && !QFile::remove(output)) {
        QFile::remove(tmpPath);
        res.error = QStringLiteral("Could not replace %1").arg(output);
        return res;
    }
    if (!QFile::rename(tmpPath, output)) {
        QFile::remove(tmpPath);
        res.error = QStringLiteral("Could not rename the temporary file");
        return res;
    }

    if (progress) progress(1.0);
    res.ok = true;
    return res;
}

AudioInfo probeFile(const QString &path)
{
    AudioInfo info;
    TagLib::MPEG::File f(CAT_TAGLIB_FILENAME(path), true, TagLib::AudioProperties::Average);
    if (!f.isValid() || !f.audioProperties()) {
        info.error = QStringLiteral("Not a valid MP3");
        return info;
    }
    const auto *p = f.audioProperties();
    if (p->sampleRate() <= 0 || p->bitrate() <= 0) {
        info.error = QStringLiteral("Not a valid MP3");
        return info;
    }
    info.ok = true;
    info.sampleRate = p->sampleRate();
    info.bitrate = p->bitrate();
    info.channels = p->channels();
    info.lengthMs = p->lengthInMilliseconds();
    if (f.hasID3v2Tag()) {
        info.id3v2Version = int(f.ID3v2Tag()->header()->majorVersion());
        info.hasCover = !f.ID3v2Tag()->frameListMap()["APIC"].isEmpty();
    }
    info.hasId3v1 = f.hasID3v1Tag();
    return info;
}

} // namespace cat
