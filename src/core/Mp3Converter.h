#pragma once

#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

namespace cat {

enum class BitrateMode { CBR, VBR, ABR };
enum class ChannelMode { Keep, Mono };

struct ConvertOptions {
    int sampleRate = 44100;            // Hz; 0 = igual que el original
    BitrateMode mode = BitrateMode::CBR;
    int bitrate = 192;                 // kbps (CBR / ABR)
    int vbrQuality = 2;                // 0 (mejor) .. 9 (VBR)
    ChannelMode channels = ChannelMode::Keep;
    int encoderQuality = 2;            // LAME -q: 0 (lento, mejor) .. 9 (rápido)
    bool copyTags = true;              // ID3v2 (excepto portada) + ID3v1
    bool copyCover = true;             // frames APIC
};

struct ConvertResult {
    bool ok = false;
    bool cancelled = false;
    QString error;
    QStringList warnings;
};

struct AudioInfo {
    bool ok = false;
    int sampleRate = 0;
    int bitrate = 0;       // kbps (media)
    int channels = 0;
    int lengthMs = 0;
    int id3v2Version = 0;  // 0 = sin ID3v2
    bool hasId3v1 = false;
    bool hasCover = false;
    QString error;
};

// LAME y soxr reservan buffers grandes en la pila; por precaución, los hilos
// que llamen a convertFile() usan más que los 512 KB por defecto de macOS.
constexpr unsigned kWorkerStackSize = 8u * 1024u * 1024u;

using ProgressFn = std::function<void(double)>; // 0.0 .. 1.0

// Decodifica `input`, lo remuestrea/recodifica según `opt` y escribe `output`.
// Escribe primero en "<output>.part" y lo renombra al terminar, así que
// `output` puede ser el mismo fichero que `input`.
ConvertResult convertFile(const QString &input, const QString &output,
                          const ConvertOptions &opt,
                          const ProgressFn &progress = {},
                          const std::atomic_bool *cancel = nullptr);

AudioInfo probeFile(const QString &path);

// Rango de bitrates válidos en MP3 para una frecuencia de muestreo.
void validBitrateRange(int sampleRate, int *minKbps, int *maxKbps);

} // namespace cat
