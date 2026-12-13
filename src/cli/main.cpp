#include "Mp3Converter.h"
#include "OutputPlanner.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QMutex>
#include <QThreadPool>

#include <atomic>
#include <cstdio>

using namespace cat;

static void print(const QString &s)
{
    static QMutex mutex;
    QMutexLocker lock(&mutex);
    std::fputs(qPrintable(s + QLatin1Char('\n')), stdout);
    std::fflush(stdout);
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("convertandtag-cli"));
    QCoreApplication::setApplicationVersion(QStringLiteral(CAT_VERSION));

    QCommandLineParser p;
    p.setApplicationDescription(QStringLiteral(
        "Batch-converts MP3 files (sample rate and bitrate), copying ID3 tags and cover art."));
    p.addHelpOption();
    p.addVersionOption();
    p.addPositionalArgument(QStringLiteral("inputs"), QStringLiteral("MP3 files or folders."), QStringLiteral("inputs..."));

    QCommandLineOption outOpt({QStringLiteral("o"), QStringLiteral("output")}, QStringLiteral("Output folder."), QStringLiteral("folder"));
    QCommandLineOption rateOpt({QStringLiteral("r"), QStringLiteral("rate")}, QStringLiteral("Sample rate in Hz (0 = original). Default 44100."), QStringLiteral("hz"), QStringLiteral("44100"));
    QCommandLineOption brOpt({QStringLiteral("b"), QStringLiteral("bitrate")}, QStringLiteral("Bitrate in kbps (CBR/ABR). Default 192."), QStringLiteral("kbps"), QStringLiteral("192"));
    QCommandLineOption vbrOpt({QStringLiteral("V"), QStringLiteral("vbr")}, QStringLiteral("Use VBR with quality 0-9 (0 = best)."), QStringLiteral("quality"));
    QCommandLineOption abrOpt(QStringLiteral("abr"), QStringLiteral("Use ABR (average bitrate) instead of CBR."));
    QCommandLineOption monoOpt(QStringLiteral("mono"), QStringLiteral("Convert to mono."));
    QCommandLineOption qOpt({QStringLiteral("q"), QStringLiteral("quality")}, QStringLiteral("LAME encoder quality 0-9. Default 2."), QStringLiteral("q"), QStringLiteral("2"));
    QCommandLineOption noTagsOpt(QStringLiteral("no-tags"), QStringLiteral("Don't copy tags."));
    QCommandLineOption noCoverOpt(QStringLiteral("no-cover"), QStringLiteral("Don't copy cover art."));
    QCommandLineOption suffixOpt(QStringLiteral("suffix"), QStringLiteral("Without -o: save next to the original with this suffix."), QStringLiteral("suffix"), QStringLiteral("_conv"));
    QCommandLineOption replaceOpt(QStringLiteral("replace"), QStringLiteral("Replace the original files."));
    QCommandLineOption overwriteOpt(QStringLiteral("overwrite"), QStringLiteral("Overwrite if the output exists (default: rename)."));
    QCommandLineOption jobsOpt({QStringLiteral("j"), QStringLiteral("jobs")}, QStringLiteral("Simultaneous conversions."), QStringLiteral("n"));

    p.addOptions({outOpt, rateOpt, brOpt, vbrOpt, abrOpt, monoOpt, qOpt, noTagsOpt, noCoverOpt,
                  suffixOpt, replaceOpt, overwriteOpt, jobsOpt});
    p.process(app);

    if (p.positionalArguments().isEmpty())
        p.showHelp(1);

    ConvertOptions opt;
    opt.sampleRate = p.value(rateOpt).toInt();
    opt.bitrate = p.value(brOpt).toInt();
    if (p.isSet(vbrOpt)) {
        opt.mode = BitrateMode::VBR;
        opt.vbrQuality = p.value(vbrOpt).toInt();
    } else if (p.isSet(abrOpt)) {
        opt.mode = BitrateMode::ABR;
    }
    opt.channels = p.isSet(monoOpt) ? ChannelMode::Mono : ChannelMode::Keep;
    opt.encoderQuality = p.value(qOpt).toInt();
    opt.copyTags = !p.isSet(noTagsOpt);
    opt.copyCover = !p.isSet(noCoverOpt);

    OutputSettings os;
    if (p.isSet(replaceOpt)) {
        os.destination = Destination::ReplaceOriginal;
    } else if (p.isSet(outOpt)) {
        os.destination = Destination::Folder;
        os.folder = QDir(p.value(outOpt)).absolutePath();
    } else {
        os.destination = Destination::SameFolderWithSuffix;
        os.suffix = p.value(suffixOpt);
    }
    os.exists = p.isSet(overwriteOpt) ? ExistsPolicy::Overwrite : ExistsPolicy::Rename;
    OutputPlanner planner(os);

    struct Job { QString in, out; };
    QList<Job> jobs;
    auto add = [&](const QString &file, const QString &base) {
        QString reason;
        const QString out = planner.plan(file, base, &reason);
        if (out.isEmpty()) print(QStringLiteral("SKIPPED  %1 (%2)").arg(file, reason));
        else jobs.append({file, out});
    };
    for (const QString &arg : p.positionalArguments()) {
        const QFileInfo fi(arg);
        if (fi.isDir()) {
            QDirIterator it(fi.absoluteFilePath(), {QStringLiteral("*.mp3"), QStringLiteral("*.MP3")},
                            QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) add(it.next(), fi.absoluteFilePath());
        } else if (fi.isFile()) {
            add(fi.absoluteFilePath(), fi.absolutePath());
        } else {
            print(QStringLiteral("NOT FOUND %1").arg(arg));
        }
    }

    QThreadPool pool;
    pool.setStackSize(kWorkerStackSize);
    if (p.isSet(jobsOpt)) pool.setMaxThreadCount(std::max(1, p.value(jobsOpt).toInt()));

    std::atomic_int failures{0};
    for (const Job &job : jobs) {
        if (!os.folder.isEmpty())
            QDir().mkpath(QFileInfo(job.out).absolutePath());
        pool.start([job, &opt, &failures] {
            const ConvertResult r = convertFile(job.in, job.out, opt);
            if (r.ok) {
                print(QStringLiteral("OK       %1 -> %2").arg(job.in, job.out));
                for (const QString &w : r.warnings) print(QStringLiteral("  warning: %1").arg(w));
            } else {
                ++failures;
                print(QStringLiteral("ERROR    %1: %2").arg(job.in, r.error));
            }
        });
    }
    pool.waitForDone();

    print(QStringLiteral("%1 converted, %2 failed").arg(jobs.size() - failures).arg(int(failures)));
    return failures ? 2 : 0;
}
