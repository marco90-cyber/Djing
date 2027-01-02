#include "djing/deck/stemstore.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QUrl>
#include <atomic>

#ifdef __WINDOWS__
#include <Windows.h>
#define ENABLE_SNDFILE_WINDOWS_PROTOTYPES 1
#endif
#include <sndfile.h>

#include "sources/audiosourcestereoproxy.h"
#include "sources/audiosourcetrackproxy.h"
#include "sources/soundsourceflac.h"
#include "sources/soundsourceproxy.h"
#include "track/track.h"
#include "util/logger.h"

namespace {

const mixxx::Logger kLogger("DjingStem");
constexpr qint64 kSampleBytes = 256 * 1024;

QMutex s_mutex;
QString s_folder;
QHash<QString, QString> s_keys; // percorso, misura e data -> chiave
std::atomic<bool> s_useOnLoad{true};

QString contentKey(const QString& trackFile) {
    const QFileInfo info(trackFile);
    if (!info.isFile()) {
        return {};
    }
    const QString id = QStringLiteral("%1|%2|%3")
                               .arg(info.absoluteFilePath())
                               .arg(info.size())
                               .arg(info.lastModified().toMSecsSinceEpoch());
    {
        const QMutexLocker locker(&s_mutex);
        const auto it = s_keys.constFind(id);
        if (it != s_keys.constEnd()) {
            return *it;
        }
    }
    QFile file(trackFile);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    // Il centro del file è solo audio: cambiare titolo o copertina non rifà il calcolo
    // se la misura resta uguale, e due brani diversi non si confondono mai.
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(QByteArray::number(file.size()));
    file.seek(file.size() / 2);
    hash.addData(file.read(kSampleBytes));
    file.seek(std::max<qint64>(0, file.size() - kSampleBytes));
    hash.addData(file.read(kSampleBytes));
    const QString key = QString::fromLatin1(hash.result().toHex().left(24));
    const QMutexLocker locker(&s_mutex);
    s_keys.insert(id, key);
    return key;
}

QList<StemInfo> stemInfos() {
    return {StemInfo(QStringLiteral("Batteria"), QColor(0xff, 0x62, 0x50)),
            StemInfo(QStringLiteral("Basso"), QColor(0x4b, 0x93, 0xff)),
            StemInfo(QStringLiteral("Strumenti"), QColor(0x45, 0xd6, 0xb5)),
            StemInfo(QStringLiteral("Voce"), QColor(0xff, 0xd2, 0x4a))};
}

} // namespace

namespace djing::stems {

void setFolder(const QString& folder) {
    QDir().mkpath(folder);
    const QMutexLocker locker(&s_mutex);
    s_folder = folder;
}

QString folder() {
    const QMutexLocker locker(&s_mutex);
    return s_folder;
}

void setUseOnLoad(bool enabled) {
    s_useOnLoad = enabled;
}

QString trackKey(const QString& trackFile) {
    return contentKey(trackFile);
}

QString targetFile(const QString& trackFile, Quality quality) {
    const QString key = contentKey(trackFile);
    if (key.isEmpty()) {
        return {};
    }
    return QDir(folder()).filePath(
            key + (quality == High ? QStringLiteral("-hq.flac") : QStringLiteral(".flac")));
}

Quality find(const QString& trackFile, QString* pStemFile) {
    for (const Quality quality : {High, Fast}) {
        const QString file = targetFile(trackFile, quality);
        if (!file.isEmpty() && QFile::exists(file)) {
            if (pStemFile) {
                *pStemFile = file;
            }
            return quality;
        }
    }
    return None;
}

void attach(const TrackPointer& pTrack, bool requested) {
    if (!pTrack) {
        return;
    }
    const QString current = pTrack->getDjingStemFile();
    if (current.isEmpty() && pTrack->hasStem()) {
        return; // è già un file Stem originale
    }
    QString file;
    if (requested || s_useOnLoad) {
        find(pTrack->getLocation(), &file);
    } else if (QFile::exists(current)) {
        file = current;
    }
    if (!file.isEmpty() && file != current) {
        // la data dice quando è servito l'ultima volta: se manca spazio vanno via i più vecchi
        QFile used(file);
        if (used.open(QIODevice::ReadWrite)) {
            used.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
        }
    }
    if (file != current) {
        pTrack->setDjingStemFile(file, file.isEmpty() ? QList<StemInfo>() : stemInfos());
    }
}

int trim(qint64 limit, const QStringList& keep) {
    const QFileInfoList files = QDir(folder()).entryInfoList({QStringLiteral("*.flac")}, QDir::Files, QDir::Time);
    qint64 used = 0;
    int removed = 0;
    for (const QFileInfo& file : files) { // dal più recente
        used += file.size();
        if (used > limit && !keep.contains(file.absoluteFilePath()) && QFile::remove(file.absoluteFilePath())) {
            ++removed;
        }
    }
    return removed;
}

bool saveClip(const TrackPointer& pTrack, SINT start, SINT end, const QString& file) {
    mixxx::AudioSource::OpenParams params;
    params.setChannelCount(mixxx::audio::ChannelCount::stereo());
    auto pSource = SoundSourceProxy(pTrack).openAudioSource(params);
    if (!pSource || end <= start) {
        return false;
    }
    const SINT frames = end - start;
    if (pSource->getSignalInfo().getChannelCount() != mixxx::audio::ChannelCount::stereo()) {
        pSource = mixxx::AudioSourceStereoProxy::create(pSource, frames);
    }
    mixxx::SampleBuffer buffer(frames * 2);
    buffer.clear();
    const auto read = pSource->readSampleFrames(
            mixxx::WritableSampleFrames(mixxx::IndexRange::between(start, end),
                    mixxx::SampleBuffer::WritableSlice(buffer.data(), buffer.size())));
    if (read.frameIndexRange().empty()) {
        return false;
    }
    SF_INFO info{};
    info.samplerate = static_cast<int>(pSource->getSignalInfo().getSampleRate());
    info.channels = 2;
    info.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
#ifdef __WINDOWS__
    SNDFILE* pFile = sf_wchar_open(
            QDir::toNativeSeparators(file).toStdWString().c_str(), SFM_WRITE, &info);
#else
    SNDFILE* pFile = sf_open(QFile::encodeName(file).constData(), SFM_WRITE, &info);
#endif
    if (!pFile) {
        return false;
    }
    sf_command(pFile, SFC_SET_CLIPPING, nullptr, SF_TRUE);
    const bool ok = sf_writef_float(pFile, buffer.data(), frames) == frames;
    sf_close(pFile);
    return ok;
}

mixxx::AudioSourcePointer open(
        const TrackPointer& pTrack, const mixxx::AudioSource::OpenParams& params) {
    // preascolto e campionatori chiedono 2 canali: a loro basta il brano originale
    if (params.getSignalInfo().getChannelCount() < mixxx::audio::ChannelCount::stem() ||
            params.stemMask()) {
        return nullptr;
    }
    const QString file = pTrack->getDjingStemFile();
    if (file.isEmpty()) {
        return nullptr;
    }
    auto pSource = std::make_shared<mixxx::SoundSourceFLAC>(QUrl::fromLocalFile(file));
    if (pSource->open(mixxx::SoundSource::OpenMode::Strict, params) !=
                    mixxx::SoundSource::OpenResult::Succeeded ||
            pSource->getSignalInfo().getChannelCount() != mixxx::audio::ChannelCount::stem()) {
        kLogger.warning() << "File degli stem illeggibile, uso il brano normale:" << file;
        pTrack->setDjingStemFile(QString(), {});
        QFile::remove(file);
        return nullptr;
    }
    return mixxx::AudioSourceTrackProxy::create(pTrack, pSource);
}

} // namespace djing::stems
