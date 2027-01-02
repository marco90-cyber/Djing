#!/usr/bin/env python3
"""Trasforma il sorgente di Mixxx (versione in MIXXX_VERSION) in Djing.

Uso: python tools/apply.py CARTELLA_MIXXX
Ogni sostituzione e' controllata: se Mixxx cambia, lo script si ferma e dice dove.
"""
import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VERSION = (ROOT / "VERSION").read_text().strip()


def patch(src, file, *pairs):
    path = src / file
    raw = path.read_bytes()
    text = raw.decode("latin-1")  # conserva ogni byte
    crlf = "\r\n" in text  # su Windows git puo' cambiare i fine riga
    for old, new in pairs:
        if crlf:
            old, new = old.replace("\n", "\r\n"), new.replace("\n", "\r\n")
        if old not in text:
            sys.exit(f"{file}: testo non trovato: {old[:80]!r}")
        text = text.replace(old, new)
    path.write_bytes(text.encode("latin-1"))


def rename_translations(path):
    """Mixxx -> Djing nei testi tradotti (UTF-16, stessa lunghezza). Restano intatti marchio e crediti."""
    data = path.read_bytes()
    old, new = "Mixxx".encode("utf-16-be"), "Djing".encode("utf-16-be")
    keep = [w.encode("utf-16-be") for w in ("Team", "e.V.", "marchio", "trademark", "Development")]
    out, pos, done = bytearray(data), 0, 0
    while (pos := data.find(old, pos)) >= 0:
        around = data[max(0, pos - 160):pos + 160]
        if not any(k in around for k in keep):
            out[pos:pos + len(old)] = new
            done += 1
        pos += len(old)
    if done < 50:
        sys.exit(f"{path.name}: solo {done} testi rinominati, formato cambiato?")
    path.write_bytes(bytes(out))


def filter_presets(src):
    """Effetti della manopola Filtro: al centro niente, girando filtro ed effetto insieme."""
    folder = src / "res/effects/chains"
    text = (folder / "Filter Echo.xml").read_text(encoding="utf-8")
    head, rest = text.split("  <Effect>\n   <MetaParameterValue>0.5</MetaParameterValue>\n   <Id>org.mixxx.effects.echo</Id>", 1)
    tail = rest.split("  </Effect>\n", 1)[1]
    both = "LINKED_LEFT_RIGHT"
    chains = {
        "Filtro Eco": ("echo", [("delay_time", 0.5, "NONE", 0), ("feedback_amount", 0.6, "NONE", 0), ("pingpong_amount", 0, "NONE", 0),
                                ("send_amount", 0, both, 0), ("quantize", 1, "NONE", 0), ("triplet", 0, "NONE", 0)]),
        "Filtro Riverbero": ("reverb", [("decay", 0.6, "NONE", 0), ("bandwidth", 1, "NONE", 0), ("damping", 0, "NONE", 0), ("send_amount", 0, both, 0)]),
        "Filtro Flanger": ("flanger", [("speed", 8, "NONE", 0), ("width", 5, "NONE", 0), ("manual", 6, "NONE", 0), ("regen", 0.4, "NONE", 0),
                                       ("mix", 0, both, 0), ("triplet", 0, "NONE", 0)]),
        "Filtro Crush": ("bitcrusher", [("bit_depth", 16, both, 1), ("downsample", 1, both, 1)]),
    }
    for name, (effect, parameters) in chains.items():
        body = "".join(f"    <Parameter>\n     <Id>{k}</Id>\n     <Value>{v}</Value>\n     <LinkType>{link}</LinkType>\n"
                       f"     <LinkInversion>{inverted}</LinkInversion>\n     <Hidden>0</Hidden>\n    </Parameter>\n" for k, v, link, inverted in parameters)
        chain = (f"{head}  <Effect>\n   <MetaParameterValue>0.5</MetaParameterValue>\n   <Id>org.mixxx.effects.{effect}</Id>\n"
                 f"   <BackendType>Built-In</BackendType>\n   <Parameters>\n{body}   </Parameters>\n  </Effect>\n{tail}")
        (folder / f"{name}.xml").write_text(chain.replace("<Name>Filter Echo</Name>", f"<Name>{name}</Name>"), encoding="utf-8", newline="\n")


def deck_features(src):
    """Effetti di Djing, stem calcolati dal deck, escursione della velocita', brani compatibili."""
    filter_presets(src)
    for name in ("effects", "stems", "deck", "library", "controller", "engine", "app"):
        shutil.copytree(ROOT / "src" / name, src / "src/djing" / name, dirs_exist_ok=True)
    sources = "".join(f"  src/djing/{f}.cpp\n" for f in (
        "effects/djingeffects", "effects/djingbeateffects", "deck/stemstore", "deck/stemmanager", "deck/dlgprefstems", "deck/djtools", "deck/matchesview", "deck/trackparts", "deck/partsview", "library/foldersfeature", "controller/controllerwatch", "controller/keyassign", "controller/assignwindow", "controller/catalog", "deck/deckextras", "library/autoanalysis", "app/housekeeping", "app/keyboardsheet"))
    (src / "src/djing/app/version.h").write_text(f'#pragma once\n\n#define DJING_VERSION "{VERSION}"\n', encoding="utf-8")
    helper = """
# Separatore di stem: programma a parte, cosi' un problema della GPU non ferma la musica
set(DJING_ORT_DIR "" CACHE PATH "Cartella di ONNX Runtime (include e lib)")
if(DJING_ORT_DIR)
  find_library(DJING_ORT_LIB onnxruntime PATHS "${DJING_ORT_DIR}/lib" NO_DEFAULT_PATH REQUIRED)
  add_executable(djing-stems src/djing/stems/main.cpp src/djing/stems/stemengine.cpp)
  target_compile_features(djing-stems PRIVATE cxx_std_20)
  set_target_properties(djing-stems PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
  target_include_directories(djing-stems PRIVATE "${DJING_ORT_DIR}/include")
  target_link_libraries(djing-stems PRIVATE "${DJING_ORT_LIB}" SndFile::sndfile)
  if(WIN32)
    target_link_libraries(djing-stems PRIVATE dxgi)
    target_compile_options(djing-stems PRIVATE /utf-8 /EHsc)
    file(GLOB DJING_ORT_DLLS "${DJING_ORT_DIR}/bin/*.dll")
    install(FILES ${DJING_ORT_DLLS} DESTINATION "${MIXXX_INSTALL_BINDIR}")
  else()
    find_package(Threads REQUIRED)
    target_link_libraries(djing-stems PRIVATE Threads::Threads)
  endif()
  install(TARGETS djing-stems RUNTIME DESTINATION "${MIXXX_INSTALL_BINDIR}")
endif()
"""
    patch(src, "CMakeLists.txt",
          ("  src/preferences/dialog/dlgpreferences.cpp\n", "  src/preferences/dialog/dlgpreferences.cpp\n" + sources),
          ("target_compile_definitions(mixxx-lib PUBLIC __SNDFILE__)\n",
           "target_compile_definitions(mixxx-lib PUBLIC __SNDFILE__)\n" + helper))
    patch(src, "src/effects/backends/builtin/builtinbackend.cpp",
          ('    pManifest->setBackendType(getType());\n', '    pManifest->setBackendType(getType());\n    djing::tune(pManifest);\n'))
    patch(src, "src/effects/backends/builtin/builtinbackend.cpp",
          ('#include "effects/backends/builtin/whitenoiseeffect.h"\n',
           '#include "effects/backends/builtin/whitenoiseeffect.h"\n#include "djing/effects/djingbeateffects.h"\n#include "djing/effects/djingeffects.h"\n'),
          ("    // Fancy effects\n", "    registerEffect<TimedFilterEffect>();\n    // Fancy effects\n    registerEffect<EchoOutEffect>();\n    registerEffect<BrakeEffect>();\n    registerEffect<BackspinEffect>();\n    registerEffect<BeatGridEffect>();\n    registerEffect<PumpEffect>();\n    registerEffect<RiserEffect>();\n"))

    # elenco degli effetti: prima quelli da serata, niente equalizzatori doppi
    patch(src, "src/effects/visibleeffectslist.cpp",
          ("    // New effects will remain hidden", """    if (doc.documentElement().firstChildElement(QStringLiteral("DjingEffects")).text() != QStringLiteral("2")) {
        const QStringList order = {QStringLiteral("org.djing.effects.echoout"),
                QStringLiteral("org.djing.effects.brake"),
                QStringLiteral("org.djing.effects.backspin"),
                QStringLiteral("org.djing.effects.timedfilter"),
                QStringLiteral("org.mixxx.effects.filter"),
                QStringLiteral("org.mixxx.effects.echo"),
                QStringLiteral("org.mixxx.effects.reverb"),
                QStringLiteral("org.djing.effects.beatgrid"),
                QStringLiteral("org.djing.effects.pump"),
                QStringLiteral("org.djing.effects.riser"),
                QStringLiteral("org.mixxx.effects.flanger"),
                QStringLiteral("org.mixxx.effects.phaser"),
                QStringLiteral("org.mixxx.effects.glitch"),
                QStringLiteral("org.mixxx.effects.tremolo"),
                QStringLiteral("org.mixxx.effects.autopan"),
                QStringLiteral("org.mixxx.effects.bitcrusher"),
                QStringLiteral("org.mixxx.effects.distortion"),
                QStringLiteral("org.mixxx.effects.whitenoise"),
                QStringLiteral("org.mixxx.effects.moogladder4filter"),
                QStringLiteral("org.mixxx.effects.pitchshift")};
        QList<EffectManifestPointer> list;
        for (const QString& id : order) {
            if (const auto pManifest = pBackendManager->getManifest(id, EffectBackendType::BuiltIn)) {
                list.append(pManifest);
            }
        }
        setList(list);
        return;
    }

    // New effects will remain hidden"""),
          ("    saveEffectsListXml(pDoc, hiddenEffects, EffectXml::kHiddenEffects);\n",
           "    saveEffectsListXml(pDoc, hiddenEffects, EffectXml::kHiddenEffects);\n"
           "    QDomElement root = pDoc->documentElement();\n"
           "    XmlParse::addElement(*pDoc, root, QStringLiteral(\"DjingEffects\"), QStringLiteral(\"2\"));\n"))

    # gli effetti della manopola Filtro arrivano anche a chi aggiorna
    patch(src, "src/effects/presets/effectchainpresetmanager.cpp",
          ("    savedPresetsDir.setFilter(QDir::Files | QDir::Readable);\n", """    for (const QString& name : {QStringLiteral("Filtro Eco"), QStringLiteral("Filtro Riverbero"), QStringLiteral("Filtro Flanger"), QStringLiteral("Filtro Crush")}) {
        const QString file = kFolderDelimiter + name + kXmlFileExtension;
        if (!QFile::exists(savedPresetsPath + file)) {
            QFile::copy(m_pConfig->getResourcePath() + kEffectChainPresetDirectory + file, savedPresetsPath + file);
        }
    }
    savedPresetsDir.setFilter(QDir::Files | QDir::Readable);
"""))
    # un effetto per deck: chi viene da una versione precedente riparte da quelli nuovi
    patch(src, "src/effects/effectsmanager.cpp",
          ("    for (int i = 0; i < data.standardEffectChainPresets.size(); i++) {\n", """    if (doc.documentElement().firstChildElement(QStringLiteral("DjingEffects")).text() != QStringLiteral("2")) {
        QFile defaults(QDir(m_pConfig->getResourcePath()).filePath(QStringLiteral("effects/djing/effects.xml")));
        QDomDocument defaultsDoc;
        if (defaults.open(QIODevice::ReadOnly) && defaultsDoc.setContent(&defaults)) {
            data.standardEffectChainPresets =
                    m_pChainPresetManager->readEffectsXml(defaultsDoc, deckStrings).standardEffectChainPresets;
        }
    }

    for (int i = 0; i < data.standardEffectChainPresets.size(); i++) {
"""))
    # scegliendo un effetto le manopole partono dai suoi valori, non da quelli dell'effetto di prima
    patch(src, "src/effects/effectslot.cpp",
          ("            slotEffectMetaParameter(m_pControlMetaParameter->get(), true);", "            m_pControlMetaParameter->set(pEffectPreset->metaParameter());\n            slotEffectMetaParameter(pEffectPreset->metaParameter(), true);"))
    # l'effetto prende il posto del brano: niente suono pulito sotto. Echo e Riverbero hanno la
    # manopola: a meta' brano ed effetto insieme, al massimo solo l'effetto
    patch(src, "src/engine/effects/engineeffect.h",
          ("    const QString& name() const {\n", """    bool djingReplaces() const {
        return m_djingReplaces;
    }

    float djingGain() const {
        return m_djingGain;
    }

    const QString& name() const {
"""),
          ("    bool m_effectRampsFromDry;\n", "    bool m_effectRampsFromDry;\n    bool m_djingReplaces;\n    bool m_djingAction;\n    float m_djingGain;\n"))
    patch(src, "src/engine/effects/engineeffect.cpp",
          ('#include "engine/effects/engineeffect.h"\n', '#include "engine/effects/engineeffect.h"\n\n#include "djing/effects/djingbeateffects.h"\n'),
          ("          m_parameters(pManifest->parameters().size()) {\n", """          m_djingReplaces(djing::replacesTrack(pManifest->id())),
          m_djingAction(djing::isDeckAction(pManifest->id())),
          m_djingGain(djing::soloGain(pManifest->id())),
          m_parameters(pManifest->parameters().size()) {
"""),
          ("    if (effectiveEffectEnableState != EffectEnableState::Disabled) {\n        //TODO", "    if (effectiveEffectEnableState != EffectEnableState::Disabled && !m_djingAction) {\n        //TODO"))
    patch(src, "src/engine/effects/engineeffectchain.h",
          ("    EffectChainMixMode::Type m_mixMode;\n", "    EffectChainMixMode::Type m_mixMode;\n    const bool m_djingDeck;\n"))
    patch(src, "src/engine/effects/engineeffectchain.cpp",
          ("          m_mixMode(EffectChainMixMode::DrySlashWet),\n", "          m_mixMode(EffectChainMixMode::DrySlashWet),\n          m_djingDeck(group.startsWith(QStringLiteral(\"[EffectRack1_EffectUnit\"))),\n"),
          ("    bool processingOccured = false;\n    if (effectiveChain", "    bool djingReplaces = false;\n    float djingGain = 1;\n    bool processingOccured = false;\n    if (effectiveChain"),
          ("                                m_mixMode == EffectChainMixMode::DryPlusWet;\n", "                                (m_djingDeck || m_mixMode == EffectChainMixMode::DryPlusWet);\n"),
          ("                    processingOccured = true;\n", "                    processingOccured = true;\n                    djingReplaces = djingReplaces || pEffect->djingReplaces();\n                    djingGain = pEffect->djingGain();\n"),
          ("            if (m_mixMode == EffectChainMixMode::DrySlashWet) {\n", """            if (m_djingDeck) {
                const auto dry = [djingReplaces](CSAMPLE mix) {
                    return djingReplaces ? 0.0f : std::min(1.0f, 2.0f - 2.0f * mix);
                };
                const auto wet = [djingReplaces, djingGain](CSAMPLE mix) {
                    return djingReplaces ? 1.0f : djingGain * std::min(1.0f, 2.0f * mix);
                };
                // gli effetti che sostituiscono il brano sfumano da soli, Echo e Riverbero no
                const bool enabling = !djingReplaces &&
                        effectiveChainEnableState == EffectEnableState::Enabling;
                const bool disabling = !djingReplaces &&
                        effectiveChainEnableState == EffectEnableState::Disabling;
                SampleUtil::copy2WithRampingGain(
                        pOut,
                        pIn,
                        enabling ? 1.0f : dry(lastCallbackMixKnob),
                        disabling ? 1.0f : dry(currentMixKnob),
                        pIntermediateInput,
                        enabling ? 0.0f : wet(lastCallbackMixKnob),
                        disabling ? 0.0f : wet(currentMixKnob),
                        static_cast<int>(numSamples));
            } else if (m_mixMode == EffectChainMixMode::DrySlashWet) {
"""))

    # lettura anticipata: 6 secondi gia' in memoria, cosi' il disco occupato non zittisce il deck
    patch(src, "src/engine/cachingreader/cachingreader.h", ("        OutroStart\n    };", "        OutroStart,\n        LookAhead // Djing: scorta, si riempie poco per volta\n    };"))
    patch(src, "src/engine/readaheadmanager.cpp",
          ("    pHintList->append(current_position);\n", """    pHintList->append(current_position);

    if (!in_reverse) {
        Hint ahead;
        ahead.type = Hint::Type::LookAhead;
        ahead.frame = current_position.frame + frameCountToCache;
        ahead.frameCount = 32 * CachingReaderChunk::kFrames;
        pHintList->append(ahead);
    }
"""))
    patch(src, "src/engine/cachingreader/cachingreader.cpp",
          ("constexpr SINT kNumberOfCachedChunksInMemory = 80;", "constexpr SINT kNumberOfCachedChunksInMemory = 128;"),
          ("        SINT hintFrame = hint.frame;\n", "        int newChunks = 0;\n        SINT hintFrame = hint.frame;\n"),
          ("                shouldWake = true;\n                pChunk = allocate", """                if (hint.type == Hint::Type::LookAhead && ++newChunks > 2) {
                    break; // un po' per volta: cue e salti hanno la precedenza
                }
                shouldWake = true;
                pChunk = allocate"""))
    patch(src, "src/analyzer/trackanalysisscheduler.cpp",
          ("kWorkerThreadPriority = QThread::LowPriority;", "kWorkerThreadPriority = QThread::LowestPriority;"))

    # il brano ricorda il file dei suoi stem
    patch(src, "src/track/track.h",
          ("    // Setter is only available internally. See setStemPointsWhileLocked\n",
           """    /// Stem calcolati da Djing: file a 8 canali da suonare al posto del brano.
    QString getDjingStemFile() const {
        const QMutexLocker lock(&m_qMutex);
        return m_djingStemFile;
    }
    void setDjingStemFile(const QString& file, const QList<StemInfo>& stemInfos);
    /// Il primo quarto di una misura, da cui si contano battute e frasi.
    mixxx::audio::FramePos getDjingBar() const {
        return mixxx::audio::FramePos(m_djingBar.load());
    }
    void setDjingBar(mixxx::audio::FramePos position) {
        m_djingBar = position.isValid() ? position.value() : std::numeric_limits<double>::quiet_NaN();
    }
    // Setter is only available internally. See setStemPointsWhileLocked
"""),
          ("    QList<StemInfo> m_stemInfo;\n", "    QList<StemInfo> m_stemInfo;\n    QString m_djingStemFile;\n    std::atomic<double> m_djingBar{std::numeric_limits<double>::quiet_NaN()};\n"),
          ("#pragma once\n", "#pragma once\n\n#include <atomic>\n#include <limits>\n"))
    patch(src, "src/track/track.cpp",
          ("bool Track::setStemInfosWhileLocked(", """void Track::setDjingStemFile(const QString& file, const QList<StemInfo>& stemInfos) {
    {
        const QMutexLocker lock(&m_qMutex);
        m_djingStemFile = file;
        m_stemInfo = stemInfos;
    }
    emit stemsUpdated();
}

bool Track::setStemInfosWhileLocked("""))
    patch(src, "src/sources/soundsourceproxy.cpp",
          ('#include "sources/soundsourcestem.h"\n', '#include "djing/deck/stemstore.h"\n#include "sources/soundsourcestem.h"\n'),
          ("""        return nullptr;
    }
    if (!openSoundSource(params)) {""", """        return nullptr;
    }
#ifdef __STEM__
    if (auto pStems = djing::stems::open(m_pTrack, params)) {
        return pStems;
    }
#endif
    if (!openSoundSource(params)) {"""))
    patch(src, "src/widget/wtrackmenu.cpp",
          ("if (enabled && pTrack && pTrack->hasStem()) {", "if (enabled && pTrack && pTrack->hasStem() && pTrack->getDjingStemFile().isEmpty()) {"))

    # caricamento nel deck, e passaggio agli stem senza perdere il punto
    patch(src, "src/mixer/basetrackplayer.h",
          ("    virtual void setupEqControls() = 0;\n", "    virtual void setupEqControls() = 0;\n    virtual void djingReload() {\n    }\n"),
          ("    void setupEqControls() final;\n", "    void setupEqControls() final;\n    /// Ricarica lo stesso brano, con i suoi stem, senza fermarlo.\n    void djingReload() final;\n"))
    patch(src, "src/mixer/basetrackplayer.cpp",
          ('#include "mixer/basetrackplayer.h"\n', '#include "mixer/basetrackplayer.h"\n\n#include "djing/deck/stemstore.h"\n'),
          ("    if (m_pPlay->toBool()) {\n        m_pPlay->set(0.0);\n    }\n",
           "    if (m_pPlay->toBool() && m_pChannelToCloneFrom != m_pChannel) {\n        m_pPlay->set(0.0);\n    }\n"),
          ("    auto pOldTrack = unloadTrack();\n\n    loadTrack(pNewTrack);\n",
           "    djing::stems::attach(pNewTrack, false);\n\n    auto pOldTrack = unloadTrack();\n\n    loadTrack(pNewTrack);\n"),
          ('ConfigKey("[Mixer Profile]", "EqAutoReset"), false)) {', 'ConfigKey("[Mixer Profile]", "EqAutoReset"), false) && m_pChannelToCloneFrom != m_pChannel) {'),
          ('ConfigKey("[Mixer Profile]", "GainAutoReset"), false)) {', 'ConfigKey("[Mixer Profile]", "GainAutoReset"), false) && m_pChannelToCloneFrom != m_pChannel) {'),
          ("void BaseTrackPlayerImpl::slotLoadFailed(", """void BaseTrackPlayerImpl::djingReload() {
    const TrackPointer pTrack = m_pLoadedTrack;
    if (!pTrack) {
        return;
    }
    const bool play = m_pPlay->toBool();
    m_pChannelToCloneFrom = m_pChannel;
    slotLoadTrack(pTrack, mixxx::StemChannelSelection(), play);
}

void BaseTrackPlayerImpl::slotLoadFailed("""))
    patch(src, "src/engine/enginebuffer.h",
          ("    QAtomicInt m_iTrackLoading;\n", """    QAtomicInt m_iTrackLoading;
    // Djing: passaggio dal brano ai suoi stem mentre suona. 1 = in corso
    QAtomicInt m_djingResume;
    // Il motore nuovo, preparato da chi carica. 0 niente, 1 pronto, 2 montato, 3 in montaggio
    QAtomicInt m_djingSwap;
    mixxx::audio::ChannelCount m_djingChannels;
    EngineBufferScaleLinear* m_pDjingLinear = nullptr;
    EngineBufferScaleST* m_pDjingST = nullptr;
#ifdef __RUBBERBAND__
    EngineBufferScaleRubberBand* m_pDjingRB = nullptr;
#endif
    void djingStemsLoaded(TrackPointer pTrack, mixxx::audio::ChannelCount channels);
    void djingMount(std::size_t bufferSize);
    void djingCapture();
    void djingSetSignal();
    // slip: rate normale del brano, parentesi aperta (scratch, loop, reverse), salto su un cue
    double m_djingPlayRate = 0;
    bool m_djingAside = false;
    bool m_djingJumped = false;
    bool m_djingReturning = false;
"""),
          ("#include <QAtomicInt>\n", "#include <QAtomicInt>\n#include <atomic>\n"))
    patch(src, "src/engine/cachingreader/cachingreader.h",
          ("#include <QAtomicInt>\n", "#include <QAtomicInt>\n#include <atomic>\n"),
          ('#include "util/fifo.h"\n', '#include "util/fifo.h"\n#include "util/samplebuffer.h"\n'),
          ("    void setScheduler(EngineWorkerScheduler* pScheduler) {\n", """    // Djing: qualche secondo di brano messo da parte, che suona mentre si aprono gli stem.
    // Richiesta e annullamento da chi carica, il resto solo dal giro audio.
    void djingBridgeRequest();
    void djingBridgeCancel() {
        m_djingBridgeState = 0;
    }
    bool djingBridgeWanted() const {
        return m_djingBridgeState == 1;
    }
    bool djingBridgeReady() const {
        return m_djingBridgeState == 2;
    }
    void djingBridgeCapture(SINT start, SINT now, SINT frames, mixxx::audio::ChannelCount channels);

    void setScheduler(EngineWorkerScheduler* pScheduler) {
"""),
          ("    QAtomicInt m_state;\n", """    QAtomicInt m_state;

    bool djingBridgeRead(SINT startSample, SINT numSamples, bool reverse, CSAMPLE* buffer, int channels) const;
    std::atomic<int> m_djingBridgeState{0}; // 1 richiesta, 2 pronta
    mixxx::SampleBuffer m_djingBridge;
    SINT m_djingBridgeStart = 0;
    SINT m_djingBridgeFrames = 0;
    int m_djingBridgeChannels = 2;
"""))
    patch(src, "src/engine/cachingreader/cachingreader.cpp",
          ("CachingReader::ReadResult CachingReader::read(SINT startSample,\n", """void CachingReader::djingBridgeRequest() {
    m_djingBridgeState = 0;
    if (m_djingBridge.size() == 0) {
        m_djingBridge = mixxx::SampleBuffer(static_cast<SINT>(4 * 48000 * mixxx::kMaxEngineChannelInputCount));
    }
    m_djingBridgeState = 1;
}

void CachingReader::djingBridgeCapture(
        SINT start, SINT now, SINT frames, mixxx::audio::ChannelCount channels) {
    constexpr SINT kPiece = 2048;
    const auto wanted = intersect(m_readableFrameIndexRange,
            mixxx::IndexRange::forward(start, std::min<SINT>(frames, m_djingBridge.size() / channels)));
    m_djingBridgeStart = wanted.start();
    m_djingBridgeFrames = 0;
    m_djingBridgeChannels = channels;
    for (SINT frame = wanted.start(); frame < wanted.end(); frame += kPiece) {
        const SINT count = std::min(kPiece, wanted.end() - frame);
        if (read(frame * channels, count * channels, false,
                    m_djingBridge.data(m_djingBridgeFrames * channels), channels) == ReadResult::AVAILABLE) {
            m_djingBridgeFrames += count;
        } else if (frame <= now) {
            m_djingBridgeStart = frame + count; // prima del punto attuale: ne basta di meno
            m_djingBridgeFrames = 0;
        } else {
            break;
        }
    }
    m_djingBridgeState = 2;
}

bool CachingReader::djingBridgeRead(
        SINT startSample, SINT numSamples, bool reverse, CSAMPLE* buffer, int channels) const {
    if (m_djingBridgeState != 2 || channels < m_djingBridgeChannels) {
        return false;
    }
    const SINT frames = numSamples / channels;
    const SINT offset = startSample / channels - (reverse ? frames : 0) - m_djingBridgeStart;
    if (offset < 0 || offset + frames > m_djingBridgeFrames) {
        return false;
    }
    const int from = m_djingBridgeChannels;
    // il brano intero diviso in parti uguali fra gli stem: sommati danno lo stesso suono
    const CSAMPLE gain = static_cast<CSAMPLE>(from) / channels;
    for (SINT i = 0; i < frames; ++i) {
        const CSAMPLE* pIn = m_djingBridge.data((offset + (reverse ? frames - 1 - i : i)) * from);
        for (int channel = 0; channel < channels; ++channel) {
            buffer[i * channels + channel] = pIn[channel % from] * gain;
        }
    }
    return true;
}

CachingReader::ReadResult CachingReader::read(SINT startSample,
"""),
          ("    if (atomicLoadRelaxed(m_state) != STATE_TRACK_LOADED) {\n        return ReadResult::UNAVAILABLE;\n",
           """    CSAMPLE* const pDjingBuffer = buffer;
    if (atomicLoadRelaxed(m_state) != STATE_TRACK_LOADED) {
        if (atomicLoadRelaxed(m_state) == STATE_TRACK_LOADING && numSamples > 0 &&
                djingBridgeRead(startSample, numSamples, reverse, pDjingBuffer, channelCount)) {
            process(); // gli stem possono essere pronti
            return ReadResult::AVAILABLE;
        }
        return ReadResult::UNAVAILABLE;
"""),
          ("                if (bufferedFrameIndexRange.empty()) {\n                    if (samplesRemaining == numSamples) {\n",
           """                if (bufferedFrameIndexRange.empty()) {
                    if (djingBridgeRead(startSample, numSamples, reverse, pDjingBuffer, channelCount)) {
                        return ReadResult::AVAILABLE;
                    }
                    if (samplesRemaining == numSamples) {
"""))
    patch(src, "src/engine/enginebuffer.cpp",
          ("void EngineBuffer::slotTrackLoading() {\n", """void EngineBuffer::slotTrackLoading() {
    if (m_djingResume.loadAcquire() == 1) {
        return; // stesso brano: si continua a suonare con la scorta gia' letta
    }
"""),
          ("    TrackPointer pOldTrack = m_pCurrentTrack;\n    m_pause.lock();\n\n    m_visualPlayPos->setInvalid();\n",
           """    if (m_djingResume.testAndSetOrdered(1, 0)) {
        djingStemsLoaded(pTrack, trackChannelCount);
        return;
    }
    TrackPointer pOldTrack = m_pCurrentTrack;
    m_pause.lock();

    m_visualPlayPos->setInvalid();
"""),
          # slip: finito lo scratch, il loop o il reverse il brano riprende da solo
          ("void EngineBuffer::processSlip(std::size_t bufferSize) {\n    // Do a single read from m_bSlipEnabled so we don't run in to race conditions.\n    bool enabled = m_pSlipButton->toBool();\n    if (enabled != m_bSlipEnabledProcessing) {\n        m_bSlipEnabledProcessing = enabled;\n        if (enabled) {\n            m_slipPos = m_playPos;\n            m_dSlipRate = m_rate_old;\n        } else {\n            // TODO(owen) assuming that looping will get canceled properly\n            seekExact(m_slipPos.toNearestFrameBoundary());\n            m_slipPos = mixxx::audio::kStartFramePos;\n        }\n    }\n\n    // Increment slip position even if it was just toggled -- this ensures the position is correct.\n    if (enabled) {\n        // `bufferSize` originates from `SoundManager::onDeviceOutputCallback`\n        // and is always a multiple of channel count, so we can safely use integer division\n        // to find the number of frames per buffer here.\n        //\n        // TODO: Check if we can replace `bufferSize` with the number of\n        // frames per buffer in most engine method signatures to avoid this\n        // back and forth calculations.\n        const std::size_t bufferFrameCount = bufferSize / m_channelCount;\n        DEBUG_ASSERT(bufferFrameCount * m_channelCount == bufferSize);\n        const mixxx::audio::FrameDiff_t slipDelta =\n                static_cast<mixxx::audio::FrameDiff_t>(bufferFrameCount) * m_dSlipRate;\n        // Simulate looping if a regular loop is active or repeat is enabled\n        bool looping = m_pLoopingControl->isLoopingEnabled();\n        if ((looping || m_pRepeat->toBool()) &&\n                m_pLoopingControl->loopOrRepeatWasEnabledBeforeSlipEnable() &&\n                !m_pLoopingControl->isLoopRollActive()) {\n            const mixxx::audio::FramePos newPos = m_slipPos + slipDelta;\n            m_slipPos = m_pLoopingControl->adjustedPositionForCurrentLoopOrRepeat(\n                    newPos,\n                    m_dSlipRate < 0);\n            if (looping) {\n                m_slipModeState = SlipModeState::Armed;\n            } else { // repeat\n                m_slipModeState = SlipModeState::Running;\n            }\n        } else {\n            m_slipPos += slipDelta;\n            m_slipModeState = SlipModeState::Running;\n        }\n    } else {\n        m_slipModeState = SlipModeState::Disabled;\n    }\n}\n",
           """void EngineBuffer::processSlip(std::size_t bufferSize) {
    // Do a single read from m_bSlipEnabled so we don't run in to race conditions.
    const bool enabled = m_pSlipButton->toBool();

    // Djing: scratch, loop e reverse sono una parentesi. Quando finiscono il brano riprende
    // dove sarebbe arrivato, senza aspettare che si spenga lo slip. Fuori dalla parentesi lo slip
    // segue il brano, quindi spegnerlo non fa nessun salto. Un salto su un cue vale come parentesi
    // aperta fino a quando si spegne lo slip.
    const bool playing = m_playButton->toBool();
    const bool ownLoop = m_pLoopingControl->isLoopingEnabled() &&
            (m_pLoopingControl->isLoopRollActive() ||
                    !m_pLoopingControl->loopOrRepeatWasEnabledBeforeSlipEnable());
    const bool aside = m_scratching_old || (m_reverse_old && m_speed_old != 0) || ownLoop;
    if (!m_scratching_old && !(m_reverse_old && m_speed_old != 0)) {
        m_djingPlayRate = playing ? m_rate_old : 0;
    }
    if (enabled != m_bSlipEnabledProcessing) {
        m_bSlipEnabledProcessing = enabled;
        if (enabled) {
            m_slipPos = m_playPos;
            m_dSlipRate = m_djingPlayRate;
            m_djingJumped = false;
        } else {
            if (m_djingAside || m_djingJumped) {
                m_slipPos += static_cast<double>(bufferSize / m_channelCount) * m_dSlipRate;
                seekExact(m_slipPos.toNearestFrameBoundary());
            }
            m_slipPos = mixxx::audio::kStartFramePos;
            m_djingJumped = false;
        }
        m_djingAside = enabled && aside;
        if (enabled) {
            m_slipModeState = SlipModeState::Running;
            return;
        }
    }

    // Increment slip position even if it was just toggled -- this ensures the position is correct.
    if (enabled && !aside && !m_djingAside && (!m_djingJumped || !playing)) {
        // il brano va per la sua strada
        m_slipPos = m_playPos;
        m_dSlipRate = m_djingPlayRate;
        m_djingJumped = false;
        m_slipModeState = SlipModeState::Running;
    } else if (enabled) {
        // `bufferSize` originates from `SoundManager::onDeviceOutputCallback`
        // and is always a multiple of channel count, so we can safely use integer division
        // to find the number of frames per buffer here.
        //
        // TODO: Check if we can replace `bufferSize` with the number of
        // frames per buffer in most engine method signatures to avoid this
        // back and forth calculations.
        const std::size_t bufferFrameCount = bufferSize / m_channelCount;
        DEBUG_ASSERT(bufferFrameCount * m_channelCount == bufferSize);
        const mixxx::audio::FrameDiff_t slipDelta =
                static_cast<mixxx::audio::FrameDiff_t>(bufferFrameCount) * m_dSlipRate;
        // Simulate looping if a regular loop is active or repeat is enabled
        bool looping = m_pLoopingControl->isLoopingEnabled();
        if ((looping || m_pRepeat->toBool()) &&
                m_pLoopingControl->loopOrRepeatWasEnabledBeforeSlipEnable() &&
                !m_pLoopingControl->isLoopRollActive()) {
            const mixxx::audio::FramePos newPos = m_slipPos + slipDelta;
            m_slipPos = m_pLoopingControl->adjustedPositionForCurrentLoopOrRepeat(
                    newPos,
                    m_dSlipRate < 0);
            if (looping) {
                m_slipModeState = SlipModeState::Armed;
            } else { // repeat
                m_slipModeState = SlipModeState::Running;
            }
        } else {
            m_slipPos += slipDelta;
            m_slipModeState = SlipModeState::Running;
        }
        if (m_djingAside && !aside) {
            // parentesi finita
            if (playing) {
                m_djingReturning = true;
                seekExact(m_slipPos.toNearestFrameBoundary());
            }
            m_djingJumped = false;
        }
        m_djingAside = aside;
    } else {
        m_slipModeState = SlipModeState::Disabled;
    }
}
"""),
          ("    if (m_iSeekPhaseQueued.fetchAndStoreRelease(0)) {\n", """    if (seekType != SEEK_NONE && m_bSlipEnabledProcessing && !paused) {
        m_djingJumped = m_djingJumped || !m_djingReturning;
    }
    m_djingReturning = false;
    if (m_iSeekPhaseQueued.fetchAndStoreRelease(0)) {
"""),
          ("    m_dSlipRate = 0;\n", "    m_dSlipRate = 0;\n    m_djingAside = false;\n    m_djingJumped = false;\n"),
          # passando da brano a stem il motore della tonalita' va rifatto (10 MB di memoria): lo fa chi carica,
          # non il giro audio, altrimenti si ferma per un attimo anche l'altro deck
          ("    m_pTrackSamples->set(trackNumFrame.toEngineSamplePos());\n    m_pTrackSampleRate->set(trackSampleRate.toDouble());\n",
           """    djingSetSignal();

    m_pTrackSamples->set(trackNumFrame.toEngineSamplePos());
    m_pTrackSampleRate->set(trackSampleRate.toDouble());
"""),
          ("""    m_sampleRate = mixxx::audio::SampleRate::fromDouble(m_pSampleRate->get());

    // If the sample rate has changed, force Rubberband to reset so that
    // it doesn't reallocate when the user engages keylock during playback.
    // We do this even if rubberband is not active.
    m_pScaleLinear->setSignal(m_sampleRate, m_channelCount);
    m_pScaleST->setSignal(m_sampleRate, m_channelCount);
#ifdef __RUBBERBAND__
    m_pScaleRB->setSignal(m_sampleRate, m_channelCount);
#endif

    if (isTrackLoaded() && m_pause.tryLock()) {
        processTrackLocked(pOutput, bufferSize, m_sampleRate);
        // release the pauselock
        m_pause.unlock();
    } else {
""", """    const bool djingLocked = m_pause.tryLock();
    if (djingLocked) {
        djingSetSignal();
    }

    if (djingLocked && isTrackLoaded()) {
        if (m_pReader->djingBridgeWanted()) {
            djingCapture();
        }
        processTrackLocked(pOutput, bufferSize, m_sampleRate);
        // release the pauselock
        m_pause.unlock();
    } else {
        if (djingLocked) {
            m_pause.unlock();
        }
"""),
          ("void EngineBuffer::process(CSAMPLE* pOutput, const std::size_t bufferSize) {\n", """/// Con m_pause chiuso: prepara i motori di velocita' e tonalita' per i canali del brano.
/// Se non cambia niente non fa niente.
void EngineBuffer::djingSetSignal() {
    m_sampleRate = mixxx::audio::SampleRate::fromDouble(m_pSampleRate->get());
    m_pScaleLinear->setSignal(m_sampleRate, m_channelCount);
    m_pScaleST->setSignal(m_sampleRate, m_channelCount);
#ifdef __RUBBERBAND__
    m_pScaleRB->setSignal(m_sampleRate, m_channelCount);
#endif
}

/// Giro audio: copia dalla scorta il pezzo che sta per suonare, compreso il loop acceso.
void EngineBuffer::djingCapture() {
    const auto sampleRate = m_pTrackSampleRate->get();
    double start = m_playPos.value();
    if (m_pLoopingControl->isLoopingEnabled()) {
        const auto loop = m_pLoopingControl->getLoopInfo();
        if (loop.startPosition.isValid() && loop.startPosition.value() < start &&
                start - loop.startPosition.value() < 2.5 * sampleRate) {
            start = loop.startPosition.value();
        }
    }
    m_pReader->djingBridgeCapture(static_cast<SINT>(start - 0.3 * sampleRate),
            static_cast<SINT>(m_playPos.value()),
            static_cast<SINT>(3.5 * sampleRate),
            m_channelCount);
}

/// Thread di lettura: gli stem sono aperti. Prepara il motore a parte e lo fa montare dal giro audio.
/// Il brano e' lo stesso, quindi posizione, loop, cue e slip restano come sono.
void EngineBuffer::djingStemsLoaded(TrackPointer pTrack, mixxx::audio::ChannelCount channels) {
    if (channels <= mixxx::audio::ChannelCount::stereo()) {
        channels = mixxx::audio::ChannelCount::stereo();
    }
    const auto sampleRate = mixxx::audio::SampleRate::fromDouble(m_pSampleRate->get());
    m_pDjingLinear = new EngineBufferScaleLinear(m_pReadAheadManager);
    m_pDjingLinear->setSignal(sampleRate, channels);
    m_pDjingLinear->clear();
    m_pDjingST = new EngineBufferScaleST(m_pReadAheadManager);
    m_pDjingST->setSignal(sampleRate, channels);
    m_pDjingST->clear();
#ifdef __RUBBERBAND__
    const auto engine = static_cast<KeylockEngine>(static_cast<int>(m_pKeylockEngine->get()));
    m_pDjingRB = new EngineBufferScaleRubberBand(m_pReadAheadManager);
    m_pDjingRB->useEngineFiner(engine == KeylockEngine::RubberBandFiner ||
            engine == KeylockEngine::RubberBandR3ShortWindow);
    m_pDjingRB->useOptionWindowShort(engine == KeylockEngine::RubberBandR3ShortWindow);
    m_pDjingRB->setSignal(sampleRate, channels);
    m_pDjingRB->clear();
#endif
    m_djingChannels = channels;
    m_djingSwap.storeRelease(1);
    for (int i = 0; i < 150 && m_djingSwap.loadAcquire() != 2; ++i) {
        QThread::msleep(2);
    }
    if (m_djingSwap.testAndSetOrdered(1, 3)) {
        // nessun giro audio, per esempio senza scheda audio
        m_pause.lock();
        djingMount(0);
        m_pause.unlock();
    }
    while (m_djingSwap.loadAcquire() != 2) {
        QThread::msleep(1);
    }
    m_djingSwap.storeRelease(0);
    // qui ci sono quelli vecchi
    delete m_pDjingLinear;
    delete m_pDjingST;
#ifdef __RUBBERBAND__
    delete m_pDjingRB;
#endif
    m_pChannelToCloneFrom = nullptr;
    emit trackLoaded(pTrack, pTrack);
}

/// Con m_pause chiuso, alla fine di un giro audio: scambia i motori. Quello vecchio fa ancora un giro,
/// che sfuma in quello nuovo.
void EngineBuffer::djingMount(std::size_t bufferSize) {
    const int before = m_channelCount;
    const int after = m_djingChannels;
    const SINT frames = static_cast<SINT>(bufferSize) / before;
    const bool fade = frames > 0 && m_speed_old != 0 && isTrackLoaded();
    if (fade) {
        m_pScale->scaleBuffer(m_pCrossfadeBuffer, static_cast<SINT>(bufferSize));
        if (after != before) {
            const int pairs = after / 2;
            for (SINT frame = frames - 1; frame >= 0; --frame) {
                CSAMPLE left = 0;
                CSAMPLE right = 0;
                for (int channel = 0; channel < before; channel += 2) {
                    left += m_pCrossfadeBuffer[frame * before + channel];
                    right += m_pCrossfadeBuffer[frame * before + channel + 1];
                }
                for (int pair = 0; pair < pairs; ++pair) {
                    m_pCrossfadeBuffer[frame * after + 2 * pair] = left / pairs;
                    m_pCrossfadeBuffer[frame * after + 2 * pair + 1] = right / pairs;
                }
            }
        }
    }
    const EngineBufferScale* const pActive = m_pScale;
    const EngineBufferScale* const pKeylock = m_pScaleKeylock;
    const EngineBufferScale* const pOldLinear = m_pScaleLinear;
    const EngineBufferScale* const pOldST = m_pScaleST;
    std::swap(m_pScaleLinear, m_pDjingLinear);
    std::swap(m_pScaleST, m_pDjingST);
#ifdef __RUBBERBAND__
    std::swap(m_pScaleRB, m_pDjingRB);
    EngineBufferScale* const pOther = m_pScaleRB;
#else
    EngineBufferScale* const pOther = m_pScaleST;
#endif
    const auto same = [&](const EngineBufferScale* pOld) -> EngineBufferScale* {
        return pOld == pOldLinear ? m_pScaleLinear : pOld == pOldST ? static_cast<EngineBufferScale*>(m_pScaleST) : pOther;
    };
    m_pScaleVinyl = m_pScaleLinear;
    m_pScaleKeylock = same(pKeylock);
    m_pScale = same(pActive);
    m_channelCount = m_djingChannels;
    m_pReadAheadManager->notifySeek(m_playPos.toSamplePos(m_channelCount));
    m_bScalerChanged = true;
    m_bCrossfadeReady = fade;
    m_lastBufferSize = static_cast<std::size_t>(frames) * after;
    m_djingSwap.storeRelease(2);
}

void EngineBuffer::process(CSAMPLE* pOutput, const std::size_t bufferSize) {
"""),
          ("    m_lastBufferSize = bufferSize;\n    m_bCrossfadeReady = false;\n", """    m_lastBufferSize = bufferSize;
    m_bCrossfadeReady = false;

    if (m_djingSwap.loadAcquire() == 1 && m_pause.tryLock()) {
        if (m_djingSwap.testAndSetOrdered(1, 3)) {
            djingMount(bufferSize);
        }
        m_pause.unlock();
    }
"""),
          # uscendo da un roll proprio a fine giro la lettura e' gia' tornata indietro: il salto serve comunque
          ("    if (position != m_playPos) {\n        if (kLogger", "    if (position != m_playPos || (!paused && (seekType & SEEK_EXACT))) {\n        if (kLogger"),
          ("    m_iTrackLoading = 0;\n    m_pChannelToCloneFrom = nullptr;\n\n    // Loading of a new track failed.",
           "    m_iTrackLoading = 0;\n    m_djingResume = 0;\n    m_pChannelToCloneFrom = nullptr;\n\n    // Loading of a new track failed."),
          ("        m_bPlayAfterLoading = play;\n", """        m_bPlayAfterLoading = play;
        if (pChannelToCloneFrom && pChannelToCloneFrom->getEngineBuffer() == this) {
            // il giro audio mette da parte qualche secondo di brano: lo suona finche' arrivano gli stem
            m_pReader->djingBridgeRequest();
            for (int i = 0; i < 100 && !m_pReader->djingBridgeReady(); ++i) {
                QThread::msleep(2);
            }
            m_djingResume.storeRelease(1);
            pChannelToCloneFrom = nullptr;
        } else {
            m_djingResume.storeRelease(0);
            m_pReader->djingBridgeCancel();
        }
"""))

    # gestore: vive quanto i deck
    patch(src, "src/coreservices.h",
          ("    std::shared_ptr<PlayerManager> m_pPlayerManager;\n",
           "    std::shared_ptr<PlayerManager> m_pPlayerManager;\n    std::unique_ptr<djing::StemManager> m_pDjingStems;\n    std::unique_ptr<djing::DjTools> m_pDjingTools;\n    std::unique_ptr<djing::DeckExtras> m_pDjingExtras;\n    std::unique_ptr<djing::PartsManager> m_pDjingParts;\n    std::unique_ptr<djing::ControllerWatch> m_pDjingController;\n    std::unique_ptr<djing::Housekeeping> m_pDjingHouse;\n    std::unique_ptr<djing::AutoAnalysis> m_pDjingAnalysis;\n"),
          ("class PlayerManager;\n", "class PlayerManager;\nnamespace djing {\nclass AutoAnalysis;\nclass ControllerWatch;\nclass Housekeeping;\nclass DeckExtras;\nclass DjTools;\nclass PartsManager;\nclass StemManager;\n}\n"))
    patch(src, "src/coreservices.cpp",
          ('#include "coreservices.h"\n', '#include "coreservices.h"\n\n#include "djing/app/housekeeping.h"\n#include "djing/controller/controllerwatch.h"\n#include "djing/deck/deckextras.h"\n#include "djing/deck/djtools.h"\n#include "djing/deck/partsview.h"\n#include "djing/deck/stemmanager.h"\n#include "djing/library/autoanalysis.h"\n'),
          ("    m_pPlayerManager->bindToLibrary(m_pLibrary.get());\n",
           "    m_pPlayerManager->bindToLibrary(m_pLibrary.get());\n    m_pDjingStems = std::make_unique<djing::StemManager>(\n"
           "            pConfig, m_pPlayerManager.get());\n"
           "    m_pDjingTools = std::make_unique<djing::DjTools>(\n            pConfig, m_pPlayerManager.get(), m_pEffectsManager.get());\n    m_pDjingExtras = std::make_unique<djing::DeckExtras>();\n    m_pDjingParts = std::make_unique<djing::PartsManager>(pConfig, m_pPlayerManager.get());\n"
           "    m_pDjingHouse = std::make_unique<djing::Housekeeping>(pConfig);\n    m_pDjingAnalysis = std::make_unique<djing::AutoAnalysis>(pConfig, m_pLibrary.get());\n"),
          ("    // Stop all pending library operations\n", "    m_pDjingController.reset();\n    m_pDjingAnalysis.reset();\n    m_pDjingHouse.reset();\n    m_pDjingParts.reset();\n    m_pDjingExtras.reset();\n    m_pDjingTools.reset();\n    m_pDjingStems.reset();\n\n    // Stop all pending library operations\n"))

    # copia della libreria a ogni avvio, e ripristino se il file si rovina
    patch(src, "src/coreservices.cpp",
          ("    return MixxxDb::initDatabaseSchema(dbConnection);\n", """    if (!MixxxDb::initDatabaseSchema(dbConnection)) {
        if (djing::restoreLibrary(m_pSettingsManager->settings()->getSettingsPath())) {
            QMessageBox::information(nullptr,
                    QStringLiteral("Djing"),
                    QStringLiteral("Copia rimessa. Riapri Djing."));
        }
        return false;
    }
    djing::backupLibrary(dbConnection, m_pSettingsManager->settings()->getSettingsPath());
    return true;
"""))

    # grandezza adatta allo schermo
    patch(src, "src/main.cpp",
          ("    if (scaleFactor > 0) {\n        qDebug() << \"Using preferences", """    if (scaleFactor <= 0) {
        scaleFactor = djing::automaticScale();
        strScaleFactor = scaleFactor > 1 ? QString::number(scaleFactor) : QString();
        scaleFactor = strScaleFactor.toDouble();
    }
    if (scaleFactor > 0) {
        qDebug() << \"Using preferences"""),
          ('#include "coreservices.h"\n', '#include "coreservices.h"\n#include "djing/app/housekeeping.h"\n'))

    # limitatore: il suono del master non distorce, e si registra gia' a posto
    patch(src, "src/engine/enginemixer.h",
          ('#include "control/controlpushbutton.h"\n', '#include "control/controlpushbutton.h"\n#include "djing/engine/limiter.h"\n'),
          ("    std::unique_ptr<ControlObject> m_pMainGain;\n", """    std::unique_ptr<ControlObject> m_pMainGain;
    std::unique_ptr<ControlPushButton> m_pDjingLimiterOn;
    std::unique_ptr<ControlObject> m_pDjingLimiting;
"""),
          ("    CSAMPLE_GAIN m_mainGainOld;\n", """    CSAMPLE_GAIN m_mainGainOld;
    djing::Limiter m_djingLimiter;
    int m_djingLimitingBlocks = 0;
    void djingLimit(std::size_t bufferSize);
"""))
    patch(src, "src/engine/enginemixer.cpp",
          ('          m_pMainGain(std::make_unique<ControlAudioTaperPot>(\n                  ConfigKey(group, "gain"), -14, 14, 0.5)),\n',
           """          m_pMainGain(std::make_unique<ControlAudioTaperPot>(
                  ConfigKey(group, "gain"), -14, 14, 0.5)),
          m_pDjingLimiterOn(std::make_unique<ControlPushButton>(
                  ConfigKey(QStringLiteral("[Djing]"), QStringLiteral("limiter")), true, 1)),
          m_pDjingLimiting(std::make_unique<ControlObject>(
                  ConfigKey(QStringLiteral("[Djing]"), QStringLiteral("limiting")))),
"""),
          ("            m_mainGainOld = mainGain;\n", "            m_mainGainOld = mainGain;\n            djingLimit(bufferSize);\n"),
          ("void EngineMixer::process(const std::size_t bufferSize) {\n", """void EngineMixer::djingLimit(std::size_t bufferSize) {
    const float gain = m_djingLimiter.process(m_main.data(),
            bufferSize,
            m_sampleRate.toDouble(),
            m_pDjingLimiterOn->toBool());
    // la spia si accende quando toglie piu' di 1 dB, e resta accesa quanto basta per vederla
    m_djingLimitingBlocks = gain < 0.89f ? 20 : std::max(0, m_djingLimitingBlocks - 1);
    const double light = m_djingLimitingBlocks > 0 ? 1 : 0;
    if (m_pDjingLimiting->get() != light) {
        m_pDjingLimiting->set(light);
    }
}

void EngineMixer::process(const std::size_t bufferSize) {
"""))

    # misure e frasi sulla forma d'onda: quarto appena visibile, primo quarto chiaro, frase colorata
    patch(src, "src/waveform/renderers/allshader/waveformrenderbeat.cpp",
          ("    initForRectangles<UniColorMaterial>(0);\n", "    initForRectangles<RGBAMaterial>(0);\n"),
          ('#include "rendergraph/material/unicolormaterial.h"\n#include "rendergraph/vertexupdaters/vertexupdater.h"\n',
           '#include "djing/deck/bars.h"\n#include "rendergraph/material/rgbamaterial.h"\n#include "rendergraph/vertexupdaters/rgbavertexupdater.h"\n'),
          ("    VertexUpdater vertexUpdater{geometry().vertexDataAs<Geometry::Point2D>()};\n",
           """    RGBAVertexUpdater vertexUpdater{geometry().vertexDataAs<Geometry::RGBAColoredPoint2D>()};
    const bool djingBars = trackInfo->getDjingBar().isValid();
    int djingBeat = djingBars
            ? djing::beatsFromBar(*trackInfo, trackBeats, *trackBeats->iteratorFrom(startPosition))
            : 1;
    const auto djingColor = [this](const QColor& color, float strength) {
        const float a = m_color.alphaF() * strength;
        return QVector4D(color.redF() * a, color.greenF() * a, color.blueF() * a, a);
    };
"""),
          ("        const float x2 = x1 + 1.f;\n", """        const bool bar = djingBars && djingBeat % djing::kBeatsPerBar == 0;
        const bool phrase = djingBars && djingBeat % djing::kBeatsPerPhrase == 0;
        const QVector4D rgba = phrase ? djingColor(QColor(0xff, 0xd2, 0x4a), 1.f)
                                      : djingColor(m_color, bar ? 1.f : djingBars ? 0.42f : 0.55f);
        ++djingBeat;
        const float x2 = x1 + (phrase ? 2.f : 1.f);
"""),
          ("vertexUpdater.addRectangle({x1, posy1}, {x2, posy2});", "vertexUpdater.addRectangle({x1, posy1}, {x2, posy2}, rgba);"),
          ("{x2, m_isSlipRenderer ? rendererBreadth / 2 : rendererBreadth});", "{x2, m_isSlipRenderer ? rendererBreadth / 2 : rendererBreadth},\n                    rgba);"),
          ("    material().setUniform(1, m_color);\n    markDirtyMaterial();\n", ""))

    # la puntina si deve vedere da lontano: bianca, larga il triplo, col bordo scuro
    patch(src, "src/waveform/renderers/allshader/waveformrendermark.cpp",
          ("""    painter.drawLine(QLineF(lineX + 1.f, 4.f, lineX + 1.f, imgHeight));
    painter.drawLine(QLineF(lineX - 1.f, 4.f, lineX - 1.f, imgHeight));
""", """    painter.fillRect(QRectF(lineX - 3.5f, 0.f, 7.f, imgHeight), m_playMarkerBackgroundColor);
"""),
          ("    painter.drawLine(QLineF(lineX, 0.f, lineX, imgHeight));\n",
           "    painter.fillRect(QRectF(lineX - 1.5f, 0.f, 3.f, imgHeight), m_playMarkerForegroundColor);\n"))

    # tastiera: SYNC copia i BPM come il tasto sullo schermo, e F3 F4 F7 F8 spostano anche da fermo
    for path in (src / "res/keyboard").glob("*.kbd.cfg"):
        text = path.read_text(encoding="utf-8")
        for old, new in (("sync_enabled ", "beatsync_tempo "), ("rate_temp_down F", "nudge_back F"), ("rate_temp_up F", "nudge_forward F")):
            if old not in text:
                sys.exit(f"{path.name}: {old}non trovato")
            text = text.replace(old, new)
        path.write_text(text, encoding="utf-8", newline="\n")

    # pagina delle impostazioni
    for theme in ("light", "dark"):
        for icon in ("stems", "helpers"):
            shutil.copy(ROOT / f"branding/icons/ic_preferences_{icon}.svg", src / "res/images/preferences" / theme)
        patch(src, "res/mixxx.qrc",
              (f"        <file>images/preferences/{theme}/ic_preferences_effects.svg</file>\n",
               "".join(f"        <file>images/preferences/{theme}/ic_preferences_{k}.svg</file>\n" for k in ("effects", "stems", "helpers"))))
    patch(src, "src/skin/legacy/legacyskinparser.cpp",
          ('#include "skin/legacy/legacyskinparser.h"\n', '#include "skin/legacy/legacyskinparser.h"\n\n#include "djing/deck/matchesview.h"\n#include "djing/deck/partsview.h"\n'),
          ('    } else if (nodeName == "Key") {\n', """    } else if (nodeName == "DjingMatches") {
        auto* pMatches = new djing::MatchesView(m_pParent, m_pLibrary, m_pPlayerManager);
        commonWidgetSetup(node, pMatches);
        result = wrapWidget(pMatches);
    } else if (nodeName == "DjingParts") {
        auto* pParts = new djing::PartsView(m_pParent, m_pContext->selectString(node, "Group"));
        commonWidgetSetup(node, pParts);
        result = wrapWidget(pParts);
    } else if (nodeName == "DjingNextPart") {
        auto* pNext = new djing::NextPartView(m_pParent, m_pContext->selectString(node, "Group"));
        commonWidgetSetup(node, pNext);
        result = wrapWidget(pNext);
    } else if (nodeName == "Key") {
"""))
    patch(src, "src/preferences/dialog/dlgpreferences.cpp",
          ('            "ic_preferences_effects.svg");\n', """            "ic_preferences_effects.svg");

    addPageWidget(PreferencesPage(
                          new djing::DlgPrefStems(this, m_pConfig),
                          new QTreeWidgetItem(contentsTreeWidget, QTreeWidgetItem::Type)),
            QStringLiteral("Stem"),
            "ic_preferences_stems.svg");

    addPageWidget(PreferencesPage(
                          new djing::DlgPrefHelpers(this, m_pConfig),
                          new QTreeWidgetItem(contentsTreeWidget, QTreeWidgetItem::Type)),
            QStringLiteral("Automatismi"),
            "ic_preferences_helpers.svg");
"""),
          ('#include "controllers/dlgprefcontrollers.h"\n', '#include "controllers/dlgprefcontrollers.h"\n#include "djing/deck/dlgprefstems.h"\n'))

    # prima apertura: finestra a tutto schermo e fondo scuro come la console
    patch(src, "src/mixxxmainwindow.cpp",
          ("QColor(0x202020)", "QColor(0x0f1114)"),
          ("    setWindowIcon(QIcon(MIXXX_ICON_PATH));\n    slotUpdateWindowTitle", """    if (m_pCoreServices->getSettings()
                    ->getValueString(ConfigKey("[MainWindow]", "geometry"))
                    .isEmpty()) {
        setWindowState(windowState() | Qt::WindowMaximized);
    }

    setWindowIcon(QIcon(MIXXX_ICON_PATH));
    slotUpdateWindowTitle"""))

    # tasto destro su tasti, barre e onde del deck: fa il suo lavoro, senza aprire il menu del brano
    patch(src, "src/widget/wtrackwidgetgroup.cpp",
          ("    pEvent->accept();\n    if (m_pCurrentTrack) {\n", """    pEvent->accept();
    if (const QWidget* pChild = childAt(pEvent->pos())) {
        for (const char* name : {"WPushButton", "WSliderComposed", "WKnobComposed", "WWaveformViewer", "WOverview", "WSpinnyBase", "WBeatSpinBox"}) {
            if (pChild->inherits(name)) {
                return;
            }
        }
    }
    if (m_pCurrentTrack) {
"""))

    # le cartelle della musica, subito sotto i brani
    patch(src, "src/library/library.cpp",
          ('#include "library/library.h"\n', '#include "library/library.h"\n\n#include "djing/library/foldersfeature.h"\n'),
          ("    addFeature(new AutoDJFeature(", "    addFeature(new djing::FoldersFeature(this, m_pConfig));\n    addFeature(new AutoDJFeature("))
    shutil.copy(ROOT / "branding/ic_library_folders.svg", src / "res/images/library/ic_library_folders.svg")
    patch(src, "res/mixxx.qrc",
          ("        <file>images/library/ic_library_computer.svg</file>", "        <file>images/library/ic_library_folders.svg</file>\n        <file>images/library/ic_library_computer.svg</file>"))

    # l'AIR+ si accende da solo, anche collegato a Djing gia' aperto
    patch(src, "src/coreservices.cpp",
          ("    m_pControllerManager = std::make_shared<ControllerManager>(pConfig);\n",
           "    m_pControllerManager = std::make_shared<ControllerManager>(pConfig);\n    m_pDjingController = std::make_unique<djing::ControllerWatch>(\n            m_pControllerManager, pConfig->getSettingsPath());\n"))
    patch(src, "src/controllers/controllermanager.h",
          ("    void devicesChanged();\n", "    void devicesChanged();\n    /// Djing: i controller stanno per essere rifatti, chi li usa li lasci\n    void djingReleaseControllers();\n"),
          ("  signals:\n", "    /// Djing: vero se il controller e' acceso nelle preferenze\n    bool djingIsEnabled(const QString& name) const;\n\n  signals:\n"),
          ("  public slots:\n", "  public slots:\n    /// Djing: cerca di nuovo i controller, quando se ne collega o scollega uno\n    void slotDjingRescan();\n"))
    patch(src, "src/controllers/controllermanager.cpp",
          ("#include \"moc_controllermanager.cpp\"\n", "#include \"djing/controller/controllerwatch.h\"\n#include \"moc_controllermanager.cpp\"\n"),
          ("        // Check if device is enabled\n        if (!m_pConfig", """        if (pController->getDataRepresentationProtocol() == DataRepresentationProtocol::MIDI) {
            djing::enableAirPlusOnce(m_pConfig, name, deviceName, resourceMappingsPath(m_pConfig));
        }

        // Check if device is enabled
        if (!m_pConfig"""),
          ("void ControllerManager::slotShutdown() {\n", """bool ControllerManager::djingIsEnabled(const QString& name) const {
    return m_pConfig->getValue(ConfigKey("[Controller]", sanitizeDeviceName(name)), 0) != 0;
}

void ControllerManager::slotDjingRescan() {
    stopPolling();
    auto locker = lockMutex(&m_mutex);
    const QList<ControllerEnumerator*> old = m_enumerators;
    m_enumerators.clear();
    m_controllers.clear();
    locker.unlock();
    for (ControllerEnumerator* pEnumerator : old) {
        delete pEnumerator; // chiude e cancella anche i suoi controller
    }
    createEnumerators();
    slotSetUpDevices();
    emit devicesChanged();
}

void ControllerManager::slotShutdown() {
"""),
          ("    // Instantiate all enumerators. Enumerators can take", "    createEnumerators();\n}\n\nvoid ControllerManager::createEnumerators() {\n    // Instantiate all enumerators. Enumerators can take"))
    patch(src, "src/controllers/controllermanager.h", ("    void updateControllerList();\n", "    void createEnumerators();\n    void updateControllerList();\n"))
    patch(src, "src/controllers/dlgprefcontrollers.cpp",
          ("    // Connections\n    connect(m_pControllerManager.get(),\n", """    // Connections
    connect(m_pControllerManager.get(),
            &ControllerManager::djingReleaseControllers,
            this,
            &DlgPrefControllers::destroyControllerWidgets);
    connect(m_pControllerManager.get(),
"""))

    # tasti riassegnati: stanno fra il controller e la mappatura
    patch(src, "src/controllers/midi/midicontroller.h",
          ("class MidiOutputHandler;\nclass MidiController;\n", "class MidiOutputHandler;\nclass MidiController;\nnamespace djing {\nclass KeyLayer;\n}\n"),
          ("    bool matchMapping(const MappingInfo& mapping) override;\n", """    bool matchMapping(const MappingInfo& mapping) override;
    /// Djing: accende o spegne la luce di un tasto riassegnato
    void djingSend(unsigned char status, unsigned char byte1, unsigned char byte2) {
        sendShortMsg(status, byte1, byte2);
    }
    /// Djing: vero se la luce non e' piu' della mappatura
    bool djingHoldsLight(unsigned char status, unsigned char byte1, unsigned char byte2);
"""),
          ("        m_pMidiController->sendShortMsg(status, byte1, byte2);\n", "        if (!m_pMidiController->djingHoldsLight(status, byte1, byte2)) {\n            m_pMidiController->sendShortMsg(status, byte1, byte2);\n        }\n"),
          ("    std::unique_ptr<LegacyMidiControllerMapping> m_pMapping;\n", "    std::unique_ptr<LegacyMidiControllerMapping> m_pMapping;\n    std::unique_ptr<djing::KeyLayer> m_pDjingKeys;\n"))
    patch(src, "src/controllers/midi/midicontroller.cpp",
          ('#include "controllers/midi/midicontroller.h"\n', '#include "controllers/midi/midicontroller.h"\n\n#include "djing/controller/keyassign.h"\n'),
          ("int MidiController::close() {\n", """bool MidiController::djingHoldsLight(unsigned char status, unsigned char byte1, unsigned char byte2) {
    return m_pDjingKeys && m_pDjingKeys->holdsLight(status, byte1, byte2);
}

int MidiController::close() {
    m_pDjingKeys.reset();
"""),
          ("    // Handles the engine\n    bool result = Controller::applyMapping", """    QHash<int, QString> names;
    const auto& mappings = m_pMapping->getInputMappings();
    for (auto it = mappings.cbegin(); it != mappings.cend(); ++it) {
        names.insert(it.value().key.status << 8 | it.value().key.control, it.value().description);
    }
    m_pDjingKeys = std::make_unique<djing::KeyLayer>(this, names);

    // Handles the engine
    bool result = Controller::applyMapping"""),
          ("    MidiKey mappingKey(status, control);\n    triggerActivity();\n", "    if (!isLearning() && m_pDjingKeys && m_pDjingKeys->receive(status, control, value)) {\n        triggerActivity();\n        return;\n    }\n    MidiKey mappingKey(status, control);\n    triggerActivity();\n"))
    patch(src, "src/controllers/controllerlearningeventfilter.h",
          ("  public slots:\n", """    /// Djing: il comando mosso da un tasto dello schermo, per il contagocce
    ConfigKey djingControl(QWidget* pWidget, Qt::MouseButton button) const {
        const auto it = m_widgetControlInfo.constFind(pWidget);
        if (it == m_widgetControlInfo.constEnd()) {
            return {};
        }
        const ControlObject* pControl = button == Qt::RightButton && it->rightClickControl
                ? it->rightClickControl
                : it->leftClickControl ? it->leftClickControl : it->clickControl;
        return pControl ? pControl->getKey() : ConfigKey();
    }

  public slots:
"""))
    patch(src, "src/widget/wpushbutton.h",
          ("  protected:\n", "  public:\n    /// Djing: la scritta sul tasto\n    QString djingText() const {\n        return m_text.value(0);\n    }\n\n  protected:\n"))
    # cambiando larghezza un tasto va ridisegnato intero, se no la scritta resta fuori posto
    patch(src, "src/widget/wpushbutton.cpp",
          ("    } else if (e->type() == QEvent::Enter) {\n        m_bHovered = true;\n", "    } else if (e->type() == QEvent::Resize) {\n        update();\n    } else if (e->type() == QEvent::Enter) {\n        m_bHovered = true;\n"))
    # le preferenze aperte mentre si collega il controller mostrano subito lo stato giusto
    patch(src, "src/controllers/dlgprefcontrollers.cpp",
          ("    destroyControllerWidgets();\n    setupControllerWidgets();\n", """    destroyControllerWidgets();
    setupControllerWidgets();
    if (m_pDlgPreferences->isVisible()) {
        for (DlgPrefController* pControllerDlg : std::as_const(m_controllerPages)) {
            pControllerDlg->slotUpdate();
        }
    }
"""),
          ("    // Connections\n", "    txtNoControllersAvailable->setText(QStringLiteral(\n            \"<b>Nessun controller collegato.</b> Quando ne colleghi uno compare qui da solo.\"));\n    // Connections\n"))

    # la colonna a sinistra: nomi lunghi accorciati (interi passandoci sopra), una riga in piu' senza la barra in basso
    patch(src, "src/widget/wlibrarysidebar.cpp",
          ("    header()->setSectionResizeMode(QHeaderView::ResizeToContents);\n", "    header()->setSectionResizeMode(QHeaderView::Stretch);\n    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);\n"),
          ("        header()->setMinimumSectionSize(viewport()->width() - 1);\n", ""))
    # riepilogo della ricerca di brani: Mixxx non l'ha tradotto. Qui gli accenti non servono
    patch(src, "src/mixxxmainwindow.cpp",
          ('tr("Scan took %1").arg(result.durationString)', 'QStringLiteral("Ricerca finita in %1").arg(result.durationString)'),
          ('tr("No changes detected.")', 'QStringLiteral("Nessuna novit\\u00e0.")'),
          ('tr("%1 tracks in total")', 'QStringLiteral("Brani in tutto: %1")'),
          ('tr("%1 new tracks found")', 'QStringLiteral("Brani nuovi: %1")'),
          ('tr("%1 moved tracks detected")', 'QStringLiteral("Brani spostati: %1")'),
          ('tr("%1 tracks are missing (%2 total)")', 'QStringLiteral("Brani non trovati: %1 (in tutto %2)")'),
          ('tr("%1 tracks have been rediscovered")', 'QStringLiteral("Brani ritrovati: %1")'),
          ('tr("Library scan finished")', 'QStringLiteral("Libreria aggiornata")'))

    # i pezzi catturati nei campioni non riempiono la libreria
    patch(src, "src/library/librarytablemodel.cpp",
          ('"WHERE (mixxx_deleted=0 AND fs_deleted=0)"',
           '"WHERE (mixxx_deleted=0 AND fs_deleted=0 "\n            "AND track_locations.directory NOT LIKE \'%/djing-campioni\')"'))

    # escursione della velocita' da 8 a 100, separata per deck e ricordata
    patch(src, "src/preferences/dialog/dlgprefdeck.cpp",
          ('    ComboBoxRateRange->addItem(tr("50%"), 50);\n    ComboBoxRateRange->addItem(tr("90%"), 90);\n',
           '    ComboBoxRateRange->addItem(tr("32%"), 32);\n    ComboBoxRateRange->addItem(tr("50%"), 50);\n    ComboBoxRateRange->addItem(tr("100%"), 100);\n'),
          ("m_iRateRangePercent <= 90)", "m_iRateRangePercent <= 100)"),
          ("    setRateRangeForAllDecks(m_iRateRangePercent);\n    // Write verified", "    // Write verified"))


def main():
    src = Path(sys.argv[1]).resolve()

    # grafica e mappature
    skin = src / "res/skins/Djing"
    if skin.exists():
        shutil.rmtree(skin)
    shutil.copytree(ROOT / "skin/Djing", skin)
    for f in (ROOT / "controllers").glob("*AIR*Plus*"):
        shutil.copy(f, src / "res/controllers")
    patch(src, "src/skin/skinloader.cpp",
          ('QString SkinLoader::getDefaultSkinName() const {\n    return "LateNight";', 'QString SkinLoader::getDefaultSkinName() const {\n    return "Djing";'))

    # nome dell'app: da qui dipende anche la cartella delle impostazioni, separata da Mixxx
    patch(src, "src/util/versionstore.cpp", ('kMixxx = QStringLiteral("Mixxx")', 'kMixxx = QStringLiteral("Djing")'))
    patch(src, "src/preferences/upgrade.cpp", ("/Local Settings/Application Data/Mixxx/", "/Local Settings/Application Data/Djing/"))
    patch(src, "src/mixxx.rc",
          ('VER_PRODUCTNAME_STR         "Mixxx\\0"', 'VER_PRODUCTNAME_STR         "Djing\\0"'),
          ('"Mixxx digital DJ software"', '"Djing, software DJ basato su Mixxx"'))

    # primo avvio: impostazioni pensate per mixare (tonalita' Camelot, KEY e SNAP accesi, effetti gia' caricati)
    (src / "res/effects/djing").mkdir(parents=True, exist_ok=True)
    shutil.copy(ROOT / "defaults/effects.xml", src / "res/effects/djing/effects.xml")
    patch(src, "src/preferences/upgrade.cpp",
          ("            m_bFirstRun = true;\n            return config;",
           """            config->set(ConfigKey(QStringLiteral("[Config]"), QStringLiteral("Locale")),
                    ConfigValue(QStringLiteral("it")));
            config->set(ConfigKey(QStringLiteral("[Config]"), QStringLiteral("show_menubar_hint")),
                    ConfigValue(0));
            config->set(ConfigKey(QStringLiteral("[Config]"), QStringLiteral("hide_menubar")),
                    ConfigValue(0));
            for (int deck = 1; deck <= 4; ++deck) {
                const QString group = QStringLiteral("[Channel%1]").arg(deck);
                config->set(ConfigKey(group, QStringLiteral("keylock")), ConfigValue(1));
                config->set(ConfigKey(group, QStringLiteral("quantize")), ConfigValue(1));
            }
            const QString effectsFile = QDir(CmdlineArgs::Instance().getSettingsPath())
                                                .filePath(QStringLiteral("effects.xml"));
            if (!QFile::exists(effectsFile)) {
                QFile::copy(QDir(config->getResourcePath())
                                    .filePath(QStringLiteral("effects/djing/effects.xml")),
                        effectsFile);
                QFile::setPermissions(effectsFile,
                        QFile::permissions(effectsFile) | QFileDevice::WriteOwner);
            }
            m_bFirstRun = true;
            return config;"""))
    path = src / "src/preferences/keydetectionsettings.h"
    text = path.read_text(encoding="utf-8")
    text, n = re.subn(r"(KEY_NOTATION,\s+|return )KEY_NOTATION_TRADITIONAL", r"\1KEY_NOTATION_LANCELOT", text)
    if n < 1:
        sys.exit("keydetectionsettings.h: formato predefinito della tonalita' non trovato")
    path.write_text(text, encoding="utf-8", newline="\n")

    # titoli corti e in italiano
    patch(src, "src/library/columncache.cpp",
          *((f'QT_TRANSLATE_NOOP("BaseTrackTableModel", "{old}")', f'"{new}"')
            for old, new in (("Overview", "Onda"), ("Cover Art", "Foto"), ("Key", "Tono"), ("Preview", "Senti"))))

    # libreria: prima le colonne che servono per scegliere il brano dopo, il resto si riattiva col tasto destro
    patch(src, "src/library/basetracktablemodel.cpp",
          ("    return column == fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_ALBUMARTIST) ||\n",
           "    return column == fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_ALBUMARTIST) ||\n" + "".join(
               f"            column == fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_{c}) ||\n"
               for c in ("ALBUM", "GENRE", "COMMENT", "LAST_PLAYED_AT", "DATETIMEADDED"))))
    patch(src, "src/widget/wtracktableviewheader.cpp",
          ("            resizeSection(i, header_size);\n        }\n    }\n}\n",
           """            resizeSection(i, header_size);
        }
    }
    const TrackModel* pTrackModel = getTrackModel();
    if (!pTrackModel) {
        return;
    }
    int visual = 0;
    const QStringList djColumns = {QStringLiteral("coverart"),
            QStringLiteral("title"),
            QStringLiteral("artist"),
            QStringLiteral("wavesummaryhex"),
            QStringLiteral("bpm"),
            QStringLiteral("key"),
            QStringLiteral("duration"),
            QStringLiteral("rating"),
            QStringLiteral("preview")};
    for (const QString& name : djColumns) {
        const int column = pTrackModel->fieldIndex(name);
        if (column >= 0 && column < count()) {
            moveSection(visualIndex(column), visual++);
        }
    }
}

/// Titolo e artista prendono lo spazio che avanza, o lo cedono quando manca.
void WTrackTableViewHeader::djingFit() {
    const TrackModel* pTrackModel = getTrackModel();
    if (!pTrackModel || width() < 200) {
        return;
    }
    const int title = pTrackModel->fieldIndex(QStringLiteral("title"));
    const int artist = pTrackModel->fieldIndex(QStringLiteral("artist"));
    if (title < 0 || artist < 0 || title >= count() || artist >= count() ||
            isSectionHidden(title) || isSectionHidden(artist)) {
        return;
    }
    // queste almeno quanto il loro titolo: si devono leggere
    for (const char* name : {"bpm", "key", "duration", "preview", "coverart", "color"}) {
        const int i = pTrackModel->fieldIndex(QString::fromLatin1(name));
        if (i >= 0 && i < count() && !isSectionHidden(i) && sectionSize(i) < sectionSizeHint(i)) {
            resizeSection(i, sectionSizeHint(i));
        }
    }
    const int room = width() - length() + sectionSize(title) + sectionSize(artist);
    const int wide = std::max(170, room * 58 / 100);
    resizeSection(title, wide);
    resizeSection(artist, std::max(120, room - wide));
}

void WTrackTableViewHeader::resizeEvent(QResizeEvent* pEvent) {
    QHeaderView::resizeEvent(pEvent);
    if (pEvent->size().width() != pEvent->oldSize().width()) {
        djingFit();
    }
}
"""))
    patch(src, "src/widget/wtracktableviewheader.h",
          ("    void leaveEvent(QEvent* pEvent) override;\n", "    void leaveEvent(QEvent* pEvent) override;\n    void resizeEvent(QResizeEvent* pEvent) override;\n    void djingFit();\n"))

    # tema scuro dell'app e finestra delle impostazioni
    (src / "src/djing").mkdir(exist_ok=True)
    for name in ("djingstyle.h", "djingstyle.cpp"):
        shutil.copy(ROOT / "src" / name, src / "src/djing")
    patch(src, "CMakeLists.txt",
          ("  src/preferences/dialog/dlgpreferences.cpp\n", "  src/preferences/dialog/dlgpreferences.cpp\n  src/djing/djingstyle.cpp\n"))
    patch(src, "src/main.cpp",
          ('QApplication::setStyle("windowsvista");', 'QApplication::setStyle("Fusion");'),
          ('QApplication::style()->objectName() != "windowsvista"', 'QApplication::style()->objectName() != "fusion"'),
          ("is not set to 'windowsvista'", "is not set to 'fusion'"),
          ("    applyStyleOverride(&args);\n\n    qInfo()", "    applyStyleOverride(&args);\n    djing::applyTheme(&app);\n\n    qInfo()"),
          ('#include "coreservices.h"\n', '#include "coreservices.h"\n#include "djing/djingstyle.h"\n'))
    patch(src, "src/preferences/dialog/dlgpreferences.cpp",
          ('#include "controllers/dlgprefcontrollers.h"\n', '#include "controllers/dlgprefcontrollers.h"\n#include "djing/djingstyle.h"\n'),
          ("    // Find accept and apply buttons\n",
           """    QHash<QString, QTreeWidgetItem*> djingPages;
    for (const PreferencesPage& page : std::as_const(m_allPages)) {
        djingPages.insert(page.iconFile, page.pTreeItem);
    }
    djing::stylePreferences(this,
            contentsTreeWidget,
            qobject_cast<QVBoxLayout*>(layoutWidget->layout()),
            djingPages);

    // Find accept and apply buttons
"""))

    deck_features(src)

    shutil.copytree(ROOT / "branding/ui", src / "res/images/djing", dirs_exist_ok=True)
    patch(src, "res/mixxx.qrc",
          ("        <file>images/mixxx-icon-logo-symbolic.svg</file>",
           "".join(f"        <file>images/djing/{f}.svg</file>\n" for f in ("check", "down", "up"))
           + "        <file>images/mixxx-icon-logo-symbolic.svg</file>"))

    # tasto nella console che apre le impostazioni complete
    patch(src, "src/mixxxmainwindow.h",
          ("class ControlObject;\n", "class ControlObject;\nclass ControlPushButton;\n"),
          ("    QSet<ControlObject*> m_skinCreatedControls;\n",
           "    QSet<ControlObject*> m_skinCreatedControls;\n    std::unique_ptr<ControlPushButton> m_pDjingPreferences;\n"))
    patch(src, "src/mixxxmainwindow.cpp",
          ("void MixxxMainWindow::initialize() {\n",
           """void MixxxMainWindow::initialize() {
    m_pDjingPreferences = std::make_unique<ControlPushButton>(
            ConfigKey(QStringLiteral("[Djing]"), QStringLiteral("preferences")));
    connect(
            m_pDjingPreferences.get(),
            &ControlObject::valueChanged,
            this,
            [this](double value) {
                if (value > 0 && m_pPrefDlg) {
                    slotOptionsPreferences();
                }
            },
            Qt::QueuedConnection);

"""),
          ('#include "controllers/keyboard/keyboardeventfilter.h"\n', '#include "control/controlpushbutton.h"\n#include "controllers/keyboard/keyboardeventfilter.h"\n'))

    # nome nei testi in italiano e versione nella finestra Informazioni
    rename_translations(src / "res/translations/mixxx_it.qm")
    patch(src, "src/dialog/dlgabout.cpp",
          ("""    version_label->setText(VersionStore::applicationName() +
            QStringLiteral(" ") + VersionStore::version());""",
           f"""    version_label->setText(QStringLiteral("Djing {VERSION}, basato su Mixxx ") +
            VersionStore::version());"""))

    # crossfader: NORMALE = curva lineare, SCRATCH = taglio netto
    patch(src, "src/engine/enginexfader.cpp", ("kTransformMin = 0.6;", "kTransformMin = 1.0;"))

    # logo di avvio e icona
    shutil.copy(ROOT / "branding/djing-logo.svg", src / "res/images/mixxx-icon-logo-symbolic.svg")
    shutil.copy(ROOT / "branding/djing-logo.svg", src / "res/images/mixxx-icon-logo-christmas.svg")
    shutil.copy(ROOT / "branding/djing.ico", src / "res/images/icons/ic_mixxx.ico")
    shutil.copy(ROOT / "branding/icons/djing.svg", src / "res/images/icons/scalable/apps/mixxx.svg")

    # programma di installazione: identita' propria, cosi' non tocca un Mixxx gia' installato
    patch(src, "CMakeLists.txt",
          ('set(CPACK_PACKAGE_NAME "Mixxx")', 'set(CPACK_PACKAGE_NAME "Djing")'),
          ('set(CPACK_PACKAGE_VENDOR "Mixxx Project")', 'set(CPACK_PACKAGE_VENDOR "marco90-cyber")'),
          ('set(CPACK_PACKAGE_INSTALL_DIRECTORY "Mixxx")', 'set(CPACK_PACKAGE_INSTALL_DIRECTORY "Djing")'),
          ('set(CPACK_PACKAGE_EXECUTABLES "mixxx;Mixxx")', 'set(CPACK_PACKAGE_EXECUTABLES "mixxx;Djing")'),
          ('set(CPACK_PACKAGE_HOMEPAGE_URL "https://www.mixxx.org/")', 'set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/marco90-cyber/Djing")'),
          ("921DC99C-4DCF-478D-B950-50685CB9E6BE", "5B1F0C62-7E0A-4C7B-9B57-3D0B7A6C1D90"),
          ("  add_subdirectory(packaging/wix)\n", ""))
    path = src / "CMakeLists.txt"
    text = path.read_text(encoding="utf-8")
    text, n = re.subn(r'  file\(\n    GENERATE OUTPUT\n      "\$\{CMAKE_CURRENT_BINARY_DIR\}/packaging/wix/MixxxUpgradePatch\.xml".*?\n  \)\n'
                      r'  set\(\n    CPACK_WIX_PATCH_FILE\n.*?\n  \)\n', "", text, flags=re.S)
    if n != 1:
        sys.exit("CMakeLists.txt: blocco di aggiornamento WiX non trovato")
    text, n = re.subn(r"^include\(CPack\)$", f'set(CPACK_PACKAGE_VERSION "{VERSION}")\ninclude(CPack)', text, flags=re.M)
    if n != 1:
        sys.exit("CMakeLists.txt: include(CPack) non trovato")
    path.write_text(text, encoding="utf-8", newline="\n")
    print(f"Djing {VERSION} applicato a {src}")


if __name__ == "__main__":
    main()
