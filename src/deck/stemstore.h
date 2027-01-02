#pragma once

// Archivio degli stem: ogni brano si calcola una volta sola. La chiave dipende dal
// contenuto del file, quindi vale anche se il brano viene spostato o rinominato.
// Licenza: GPL-2.0-or-later

#include <QString>

#include "sources/audiosource.h"
#include "track/track_decl.h"

namespace djing::stems {

enum Quality { None = 0,
    Fast = 1,
    High = 2 };

void setFolder(const QString& folder);
QString folder();

/// Riconosce il brano dal contenuto: non cambia se lo sposti o lo rinomini.
QString trackKey(const QString& trackFile);

/// Se spento, gli stem salvati si usano solo quando li chiede il DJ.
void setUseOnLoad(bool enabled);

/// Dove va salvato il risultato di un modello per questo brano.
QString targetFile(const QString& trackFile, Quality quality);

/// La versione migliore già pronta.
Quality find(const QString& trackFile, QString* pStemFile = nullptr);

/// Collega al brano gli stem già pronti. Va chiamato prima di caricarlo in un deck.
void attach(const TrackPointer& pTrack, bool requested);

/// Tiene gli stem usati da poco fino a `limit` byte ed elimina gli altri. Torna quanti ne ha tolti.
int trim(qint64 limit, const QStringList& keep);

/// Salva un pezzo del brano (in campioni per canale) come WAV stereo.
bool saveClip(const TrackPointer& pTrack, SINT start, SINT end, const QString& file);

/// Audio a 8 canali del brano, o niente se vanno usati i 2 canali normali.
mixxx::AudioSourcePointer open(
        const TrackPointer& pTrack, const mixxx::AudioSource::OpenParams& params);

} // namespace djing::stems
