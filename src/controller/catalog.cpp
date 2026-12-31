#include "djing/controller/catalog.h"

#include <QHash>
#include <initializer_list>

namespace djing {

namespace {

const QString kDeck = QStringLiteral("[Channel1]");
const QString kDjing = QStringLiteral("[Djing]");
const QString kUnit = QStringLiteral("[EffectRack1_EffectUnit1]");
const QString kSlot = QStringLiteral("[EffectRack1_EffectUnit1_Effect1]");
const QString kEq = QStringLiteral("[EqualizerRack1_[Channel1]_Effect1]");

constexpr bool kKnob = true;
constexpr bool kLight = true;

std::vector<Action> makeActions() {
    std::vector<Action> list;
    QString title;
    const auto deck = [&](const char* name, const QString& item, bool light = false, const QString& group = kDeck) {
        list.push_back({title, QString::fromUtf8(name), ConfigKey(group, item), false, light, 0, true});
    };
    const auto numbered = [&](const char* name, const char* item, std::initializer_list<const char*> values, bool light = false, const QString& group = kDeck) {
        for (const char* value : values) {
            const QString shown = QString::fromLatin1(value);
            static const QHash<QString, QString> kFractions = {
                    {QStringLiteral("0.0625"), QStringLiteral("1/16")},
                    {QStringLiteral("0.125"), QStringLiteral("1/8")},
                    {QStringLiteral("0.25"), QStringLiteral("1/4")},
                    {QStringLiteral("0.5"), QStringLiteral("1/2")}};
            list.push_back({title,
                    QString::fromUtf8(name).arg(kFractions.value(shown, shown)),
                    ConfigKey(group, QString::fromLatin1(item).arg(shown)),
                    false,
                    light,
                    0,
                    group != kDjing});
        }
    };
    const auto knob = [&](const char* name, const QString& group, const QString& item, bool side = true) {
        list.push_back({title, QString::fromUtf8(name), ConfigKey(group, item), kKnob, false, 0, side});
    };
    const auto global = [&](const char* name, const QString& group, const char* item, bool light = false) {
        list.push_back({title, QString::fromUtf8(name), ConfigKey(group, QString::fromLatin1(item)), false, light, 0, false});
    };

    title = QStringLiteral("Riproduzione");
    deck("Play / Pausa", QStringLiteral("play"), kLight);
    deck("Play sulla prossima frase", QStringLiteral("phrase_toggle"), kLight);
    deck("Cue", QStringLiteral("cue_default"), kLight);
    deck("Torna all'inizio", QStringLiteral("start_stop"));
    deck("Riparti dal cue", QStringLiteral("play_stutter"));
    deck("Slip", QStringLiteral("slip_enabled"), kLight);
    global("Slip su tutti i deck", kDjing, "slip_all", kLight);
    deck("Censura (al contrario finché premi)", QStringLiteral("reverseroll"), kLight);
    deck("Al contrario", QStringLiteral("reverse"), kLight);
    deck("Freno", QStringLiteral("brake"));
    deck("Giro indietro", QStringLiteral("spinback"));
    deck("Avanti veloce", QStringLiteral("fwd"));
    deck("Indietro veloce", QStringLiteral("back"));
    deck("Ripeti il brano", QStringLiteral("repeat"), kLight);
    deck("Carica il brano scelto", QStringLiteral("LoadSelectedTrack"));
    deck("Togli il brano", QStringLiteral("eject"));

    title = QStringLiteral("Cue");
    numbered("Cue %1", "hotcue_%1_activate", {"1", "2", "3", "4", "5", "6", "7", "8"}, kLight);
    numbered("Cancella cue %1", "hotcue_%1_clear", {"1", "2", "3", "4", "5", "6", "7", "8"});

    title = QStringLiteral("Pad della pagina aperta");
    numbered("Pad %1 della pagina aperta", "page_pad_%1", {"1", "2", "3", "4", "5", "6", "7", "8"}, kLight);

    title = QStringLiteral("Loop");
    deck("Loop acceso / spento", QStringLiteral("beatloop_activate"), kLight);
    deck("Dimezza il loop", QStringLiteral("loop_halve"));
    deck("Raddoppia il loop", QStringLiteral("loop_double"));
    deck("Esci o rientra nel loop", QStringLiteral("reloop_toggle"), kLight);
    deck("Inizio del loop", QStringLiteral("loop_in"));
    deck("Fine del loop", QStringLiteral("loop_out"));
    numbered("Loop di %1", "beatloop_%1_toggle", {"0.25", "0.5", "1", "2", "4", "8", "16", "32"}, kLight);

    title = QStringLiteral("Roll");
    numbered("Roll di %1", "beatlooproll_%1_activate", {"0.0625", "0.125", "0.25", "0.5", "1", "2", "4", "8"}, kLight);

    title = QStringLiteral("Slicer");
    numbered("Slicer, battuta %1", "slice_%1", {"1", "2", "3", "4", "5", "6", "7", "8"}, kLight);

    title = QStringLiteral("Salti");
    deck("Salta indietro", QStringLiteral("beatjump_backward"));
    deck("Salta avanti", QStringLiteral("beatjump_forward"));
    numbered("Salta indietro di %1", "beatjump_%1_backward", {"1", "4", "8", "16", "32"});
    numbered("Salta avanti di %1", "beatjump_%1_forward", {"1", "4", "8", "16", "32"});

    title = QStringLiteral("Velocità e sync");
    deck("Sync", QStringLiteral("beatsync_tempo"), kLight);
    deck("Allinea le battute", QStringLiteral("beatsync_phase"));
    deck("Sposta un poco indietro", QStringLiteral("nudge_back"));
    deck("Sposta un poco avanti", QStringLiteral("nudge_forward"));
    deck("Velocità a zero", QStringLiteral("rate_set_zero"));
    deck("Cambia escursione", QStringLiteral("rate_range_step"));
    deck("Accelera finché premi", QStringLiteral("rate_temp_up"));
    deck("Rallenta finché premi", QStringLiteral("rate_temp_down"));
    deck("Batti il tempo", QStringLiteral("bpm_tap"));
    knob("Velocità", kDeck, QStringLiteral("rate"));

    title = QStringLiteral("Tonalità");
    deck("Blocca la tonalità (KEY)", QStringLiteral("keylock"), kLight);
    deck("Un semitono in più", QStringLiteral("pitch_up"));
    deck("Un semitono in meno", QStringLiteral("pitch_down"));
    deck("Tonalità originale", QStringLiteral("reset_key"));
    deck("Accorda all'altro deck", QStringLiteral("sync_key"));

    title = QStringLiteral("Effetto");
    deck("Effetto acceso / spento", QStringLiteral("group_[Channel1]_enable"), kLight, kUnit);
    deck("Effetto precedente", QStringLiteral("prev_effect"), false, kSlot);
    deck("Effetto successivo", QStringLiteral("next_effect"), false, kSlot);
    deck("Regolazioni dell'effetto", QStringLiteral("fx_params1"), kLight, kDjing);
    knob("Quanto effetto", kDjing, QStringLiteral("fx_amount1"));
    knob("Quanto effetto, tutti i deck", kDjing, QStringLiteral("fx_amount_all"), false);
    knob("Seconda regolazione dell'effetto", kDjing, QStringLiteral("fx_second1"));
    knob("Seconda regolazione, tutti i deck", kDjing, QStringLiteral("fx_second_all"), false);
    deck("Effetto solo sulla voce", QStringLiteral("group_[Channel1_Stem4]_enable"), kLight, kUnit);
    deck("Effetto solo sugli strumenti", QStringLiteral("group_[Channel1_Stem3]_enable"), kLight, kUnit);
    deck("Effetto solo sul basso", QStringLiteral("group_[Channel1_Stem2]_enable"), kLight, kUnit);
    deck("Effetto solo sulla batteria", QStringLiteral("group_[Channel1_Stem1]_enable"), kLight, kUnit);

    title = QStringLiteral("Stem");
    deck("Calcola o usa gli stem", QStringLiteral("stems_make"));
    deck("Muto voce", QStringLiteral("mute"), kLight, QStringLiteral("[Channel1_Stem4]"));
    deck("Muto strumenti", QStringLiteral("mute"), kLight, QStringLiteral("[Channel1_Stem3]"));
    deck("Muto basso", QStringLiteral("mute"), kLight, QStringLiteral("[Channel1_Stem2]"));
    deck("Muto batteria", QStringLiteral("mute"), kLight, QStringLiteral("[Channel1_Stem1]"));
    deck("Solo voce", QStringLiteral("stems_only_vocals"), kLight);
    deck("Senza voce", QStringLiteral("stems_no_vocals"), kLight);
    deck("Solo batteria", QStringLiteral("stems_only_drums"), kLight);
    deck("Tutti gli stem", QStringLiteral("stems_all"), kLight);
    deck("Equalizzatore sugli stem", QStringLiteral("stem_eq"), kLight);
    global("Equalizzatore sugli stem, tutti i deck", kDjing, "stem_eq_all", kLight);
    knob("Volume voce", kDeck, QStringLiteral("stem_vocal"));
    knob("Volume strumenti", kDeck, QStringLiteral("stem_music"));
    knob("Volume ritmo", kDeck, QStringLiteral("stem_beat"));

    title = QStringLiteral("Mixer");
    deck("Preascolto in cuffia", QStringLiteral("pfl"), kLight);
    deck("Muto alti", QStringLiteral("button_parameter3"), kLight, kEq);
    deck("Muto medi", QStringLiteral("button_parameter2"), kLight, kEq);
    deck("Muto bassi", QStringLiteral("button_parameter1"), kLight, kEq);
    deck("Cambia effetto alla manopola Filtro", QStringLiteral("filter_fx"), kLight);
    knob("Volume", kDeck, QStringLiteral("volume"));
    knob("Gain", kDeck, QStringLiteral("pregain"));
    knob("Alti", kEq, QStringLiteral("parameter3"));
    knob("Medi", kEq, QStringLiteral("parameter2"));
    knob("Bassi", kEq, QStringLiteral("parameter1"));
    knob("Filtro", QStringLiteral("[QuickEffectRack1_[Channel1]]"), QStringLiteral("super1"));
    knob("Crossfader", QStringLiteral("[Master]"), QStringLiteral("crossfader"), false);
    knob("Volume generale", QStringLiteral("[Master]"), QStringLiteral("gain"), false);
    knob("Cuffia, mix", QStringLiteral("[Master]"), QStringLiteral("headMix"), false);
    knob("Cuffia, volume", QStringLiteral("[Master]"), QStringLiteral("headGain"), false);
    knob("Risonanza del filtro", kDjing, QStringLiteral("filter_resonance"), false);
    global("Risonanza accesa / spenta", kDjing, "filter_resonance_on", kLight);
    global("Cuffia, solo preascolto", kDjing, "head_cue");
    global("Cuffia, metà preascolto e metà master", kDjing, "head_mix");

    title = QStringLiteral("Campioni");
    numbered("Campione %1", "sample_%1", {"1", "2", "3", "4", "5", "6", "7", "8"}, false, kDjing);
    deck("Cattura in un campione", QStringLiteral("capture"));

    title = QStringLiteral("Libreria");
    global("Apri o carica", QStringLiteral("[Library]"), "GoToItem");
    global("Cartelle o brani", kDjing, "browse_panel");
    global("Apri la cartella, o metti il brano in Automix", kDjing, "browse_enter");
    global("Brano sopra", QStringLiteral("[Library]"), "MoveUp");
    global("Brano sotto", QStringLiteral("[Library]"), "MoveDown");
    global("Cambia pannello", QStringLiteral("[Library]"), "MoveFocusForward");
    deck("Brani adatti", QStringLiteral("find_matching"));
    global("Libreria grande", QStringLiteral("[Skin]"), "show_maximized_library", kLight);

    title = QStringLiteral("Controller e finestra");
    deck("Passa a C o D", QStringLiteral("controller_switch1"), kLight, kDjing);
    deck("Manopola Gain: gain o filtro", QStringLiteral("controller_filter1"), kLight, kDjing);
    global("Sensore AIR acceso / spento", kDjing, "controller_air", kLight);
    global("Vinyl: jog scratch o spinta", kDjing, "vinyl", kLight);
    global("4 deck", QStringLiteral("[Skin]"), "show_4decks", kLight);
    global("Mostra le onde affiancate", kDjing, "waves_on");
    global("Nascondi le onde affiancate", kDjing, "waves_off");
    global("Barra effetti", QStringLiteral("[Skin]"), "show_effectrack", kLight);
    global("Registra", QStringLiteral("[Recording]"), "toggle_recording", kLight);
    global("Automix", QStringLiteral("[AutoDJ]"), "enabled", kLight);
    global("Automix, passa al prossimo", QStringLiteral("[AutoDJ]"), "fade_now");
    global("Nessuna azione", kDjing, "nothing");
    return list;
}

std::vector<Action> makeLightSources() {
    std::vector<Action> list;
    const auto add = [&list](const char* title, const char* name, const QString& group, const char* item, double equals = 0, bool side = true) {
        list.push_back({QString::fromUtf8(title), QString::fromUtf8(name), ConfigKey(group, QString::fromLatin1(item)), false, true, equals, side});
    };
    add("Fissa", "Sempre spenta", kDjing, "light_off", 0, false);
    add("Fissa", "Sempre accesa", kDjing, "light_on", 0, false);
    add("Battito", "A ogni battito", kDeck, "beat_active");
    add("Battito", "Battito 1 di 4", kDeck, "beat_in_bar", 1);
    add("Battito", "Battito 2 di 4", kDeck, "beat_in_bar", 2);
    add("Battito", "Battito 3 di 4", kDeck, "beat_in_bar", 3);
    add("Battito", "Battito 4 di 4", kDeck, "beat_in_bar", 4);
    add("Brano", "Play: fissa in play, lampeggia in pausa", kDeck, "play_light");
    add("Brano", "Vinyl: lampeggia con lo slip acceso", kDjing, "vinyl_light", 0, false);
    add("Brano", "Brano caricato", kDeck, "track_loaded");
    add("Brano", "Il brano sta per finire", kDeck, "end_of_track");
    add("Brano", "Volume troppo alto", kDeck, "peak_indicator");
    for (int i = 1; i <= 8; ++i) {
        list.push_back({QStringLiteral("Campioni"),
                QStringLiteral("Campione %1 che suona").arg(i),
                ConfigKey(QStringLiteral("[Sampler%1]").arg(i), QStringLiteral("play_indicator")),
                false,
                true,
                0,
                false});
    }
    for (const Action& action : actions()) {
        if (action.light) {
            list.push_back(action);
        }
    }
    return list;
}

} // namespace

const std::vector<Action>& actions() {
    static const std::vector<Action> kActions = makeActions();
    return kActions;
}

const std::vector<Action>& lightSources() {
    static const std::vector<Action> kSources = makeLightSources();
    return kSources;
}

const std::vector<ControlRow>& airPlusRows() {
    static const std::vector<ControlRow> kRows = [] {
        constexpr int kNote = 0x90;
        constexpr int kTurn = 0xB0;
        std::vector<ControlRow> rows;
        const auto key = [&rows](const QString& name, int left, int right, const QString& usual, const QString& usualShift, int shiftOffset = 0) {
            ControlRow row;
            row.name = name;
            row.left = {kNote, left, false};
            row.shiftLeft = {kNote, left + shiftOffset, true};
            if (right > 0) {
                row.right = {kNote, right, false};
                row.shiftRight = {kNote, right + shiftOffset, true};
            }
            row.usual = usual;
            row.usualShift = usualShift;
            rows.push_back(row);
        };
        const auto turn = [&rows](const char* name, int left, int right, const char* usual, bool fixed = false) {
            ControlRow row;
            row.name = QString::fromUtf8(name);
            row.left = {kTurn, left, false};
            if (right > 0) {
                row.right = {kTurn, right, false};
            }
            row.usual = QString::fromUtf8(usual);
            row.fixed = fixed;
            rows.push_back(row);
        };
        const auto text = [](const char* value) {
            return QString::fromUtf8(value);
        };
        key(text("PLAY"), 0x11, 0x2C, text("Play / Pausa"), text("Riparti dal cue"));
        key(text("CUE"), 0x12, 0x2D, text("Cue"), text("Torna all'inizio"));
        key(text("SYNC"), 0x13, 0x2E, text("Sync"), text("Allinea le battute"));
        for (int i = 0; i < 4; ++i) {
            key(QStringLiteral("PAD CUE %1").arg(i + 1), 0x44 + i, 0x4C + i, QStringLiteral("Cue %1").arg(i + 1), QStringLiteral("Cancella cue %1").arg(i + 1));
        }
        for (int i = 0; i < 4; ++i) {
            key(QStringLiteral("PAD SAMPLE %1").arg(i + 1), 0x48 + i, 0x50 + i, QStringLiteral("Cue %1").arg(i + 5), QStringLiteral("Cancella cue %1").arg(i + 5));
        }
        const char* const fx[8][2] = {{"Effetto acceso / spento", "Sensore AIR sul filtro"},
                {"Effetto precedente", "Sensore AIR sull'effetto"},
                {"Effetto successivo", "Regolazioni dell'effetto"},
                {"Slip", "Censura (al contrario finché premi)"},
                {"Loop di 1", "Dimezza il loop"},
                {"Loop di 2", "Raddoppia il loop"},
                {"Loop di 4", "Salta indietro di 4"},
                {"Loop di 8", "Salta avanti di 4"}};
        for (int i = 0; i < 8; ++i) {
            key(QStringLiteral("FX %1").arg(i + 1), 0x01 + i, 0x1C + i, text(fx[i][0]), text(fx[i][1]), 8);
        }
        key(text("FILTRO"), 0x17, 0x32, text("Manopola Gain: gain o filtro"), text("Blocca la tonalità (KEY)"));
        key(text("LISTEN"), 0x19, 0x34, text("Preascolto in cuffia"), text("Passa a C o D"));
        key(text("LOAD"), 0x1A, 0x35, text("Carica il brano scelto"), text("Carica il brano scelto"));
        turn("VOLUME", 0x02, 0x09, "Volume");
        turn("PITCH", 0x04, 0x0A, "Velocità");
        turn("ALTI", 0x05, 0x0B, "Alti");
        turn("MEDI", 0x06, 0x0C, "Medi");
        turn("BASSI", 0x07, 0x0D, "Bassi");
        turn("GAIN", 0x08, 0x0E, "Gain o filtro");
        turn("CROSSFADER", 0x01, 0, "Crossfader");
        turn("SENSORE AIR", 0x0F, 0, "Filtro o effetto");
        rows.back().shiftLeft = {kTurn, 0x0F, true};
        rows.back().usualShift = text("Filtro o effetto");
        key(text("MAGIC"), 0x42, 0, text("Sensore AIR acceso / spento"), text("Sensore AIR acceso / spento"));
        key(text("VINYL"), 0x39, 0, text("Vinyl: jog scratch o spinta"), text("Vinyl: jog scratch o spinta"));
        key(text("REC"), 0x41, 0, text("Registra"), text("Registra"));
        key(text("CUFFIA CUE"), 0x37, 0, text("Cuffia, solo preascolto"), text("Cuffia, solo preascolto"));
        key(text("CUFFIA MIX"), 0x38, 0, text("Cuffia, metà preascolto e metà master"), text("Cuffia, metà preascolto e metà master"));
        key(text("BROWSE PREMUTO"), 0x43, 0, text("Apri o carica"), text("Cambia pannello"));
        turn("BROWSE", 0x6A, 0, "Scorre la libreria", true);
        turn("JOG", 0x66, 0x67, "Scratch e spinta", true);
        rows.back().shiftLeft = {kTurn, 0x66, true};
        rows.back().shiftRight = {kTurn, 0x67, true};
        rows.back().usualShift = text("Avanti e indietro veloce");

        const auto light = [&rows](const QString& name, int left, int right, const QString& usual) {
            ControlRow row;
            row.name = QStringLiteral("LUCE ") + name;
            row.left = {PhysicalKey::kLight, left, false};
            if (right > 0) {
                row.right = {PhysicalKey::kLight, right, false};
            }
            row.usual = usual;
            row.light = true;
            rows.push_back(row);
        };
        light(text("PLAY"), 0x11, 0x2C, text("Play / Pausa"));
        light(text("CUE"), 0x12, 0x2D, text("Cue"));
        light(text("SYNC"), 0x13, 0x2E, text("Sync"));
        for (int i = 0; i < 4; ++i) {
            light(QStringLiteral("PAD CUE %1").arg(i + 1), 0x44 + i, 0x4C + i, QStringLiteral("Cue %1").arg(i + 1));
        }
        for (int i = 0; i < 4; ++i) {
            light(QStringLiteral("PAD SAMPLE %1").arg(i + 1), 0x48 + i, 0x50 + i, QStringLiteral("Cue %1").arg(i + 5));
        }
        const char* const fxLight[8] = {"Effetto acceso / spento", "Spenta", "Spenta", "Slip", "Loop di 1", "Loop di 2", "Loop di 4", "Loop di 8"};
        for (int i = 0; i < 8; ++i) {
            light(QStringLiteral("FX %1").arg(i + 1), 0x01 + i, 0x1C + i, text(fxLight[i]));
        }
        light(text("FILTRO"), 0x17, 0x32, text("Manopola Gain: gain o filtro"));
        light(text("LISTEN"), 0x19, 0x34, text("Preascolto in cuffia"));
        for (int i = 0; i < 4; ++i) {
            light(QStringLiteral("BATTITO %1").arg(i + 1), 0x54 + i, 0x58 + i, QStringLiteral("Battito %1 di 4").arg(i + 1));
        }
        light(text("MAGIC"), 0x42, 0, text("Sensore AIR acceso / spento"));
        light(text("VINYL"), 0x39, 0, text("Vinyl: jog scratch o spinta"));
        light(text("REC"), 0x41, 0, text("Registra"));
        light(text("CUFFIA CUE"), 0x37, 0, text("Cuffia, solo preascolto"));
        light(text("CUFFIA MIX"), 0x38, 0, text("Cuffia, metà preascolto e metà master"));
        return rows;
    }();
    return kRows;
}

namespace {

/// Riempie una mappatura pronta: ogni voce vale per i due lati.
class Builder {
  public:
    enum Variant { Plain, Shift, Hold };

    void key(const char* row, Variant variant, const ConfigKey& control, int holdMillis = 500) {
        put(find(row, false), variant, control, holdMillis, 0, false);
    }
    void light(const char* row, const ConfigKey& control, double equals = 0, bool blink = false) {
        put(find(row, true), Plain, control, 500, equals, blink);
    }
    KeyMap keys;

  private:
    static const ControlRow* find(const char* name, bool light) {
        const QString wanted = (light ? QStringLiteral("LUCE ") : QString()) + QString::fromLatin1(name);
        for (const ControlRow& row : airPlusRows()) {
            if (row.name == wanted) {
                return &row;
            }
        }
        return nullptr;
    }
    void put(const ControlRow* pRow, Variant variant, const ConfigKey& control, int holdMillis, double equals, bool blink) {
        if (!pRow) {
            return;
        }
        for (int side = 0; side < 2; ++side) {
            PhysicalKey key = variant == Shift ? (side ? pRow->shiftRight : pRow->shiftLeft)
                                               : (side ? pRow->right : pRow->left);
            if (!key.isValid()) {
                continue;
            }
            key.hold = variant == Hold;
            KeyAction action;
            action.followDeck = pRow->right.isValid() && deckOf(control) > 0;
            action.control = action.followDeck ? onDeck(control, 1, side + 1) : control;
            action.name = sourceName(control, equals, pRow->light) + (blink ? QStringLiteral(", lampeggia") : QString());
            action.physical = pRow->name;
            action.holdMillis = holdMillis;
            action.equals = equals;
            action.blink = blink;
            keys.insert(key.toString(), action);
        }
    }
};

/// La mappatura "2026" che Marco usa su VirtualDJ, tradotta comando per comando.
KeyMap mapping2026() {
    using enum Builder::Variant;
    Builder b;
    const auto deck = [](const char* item) {
        return ConfigKey(kDeck, QString::fromLatin1(item));
    };
    const auto djing = [](const char* item) {
        return ConfigKey(kDjing, QString::fromLatin1(item));
    };
    b.key("SYNC", Shift, deck("bpm_tap"));
    b.key("VINYL", Shift, djing("slip_all"));
    b.key("REC", Plain, djing("slip_all"));
    b.key("FX 1", Plain, ConfigKey(kSlot, QStringLiteral("prev_effect")));
    b.key("FX 2", Plain, ConfigKey(kSlot, QStringLiteral("next_effect")));
    b.key("FX 3", Plain, ConfigKey(kUnit, QStringLiteral("group_[Channel1]_enable")));
    b.key("FX 3", Shift, ConfigKey(kUnit, QStringLiteral("group_[Channel1]_enable")));
    b.key("FX 4", Plain, deck("rate_set_zero"));
    b.key("FX 5", Plain, deck("loop_halve"));
    b.key("FX 6", Plain, deck("loop_double"));
    b.key("FX 7", Plain, deck("beatloop_activate"));
    b.key("FX 8", Plain, deck("reverseroll"));
    b.key("FX 5", Shift, deck("beatlooproll_0.125_activate"));
    b.key("FX 6", Shift, deck("beatlooproll_0.25_activate"));
    b.key("FX 7", Shift, deck("beatlooproll_0.5_activate"));
    b.key("FX 8", Shift, deck("beatlooproll_1_activate"));
    b.key("FILTRO", Plain, deck("filter_fx"));
    b.key("FILTRO", Hold, djing("controller_filter1"));
    b.key("LOAD", Plain, deck("LoadSelectedTrack"));
    b.key("LOAD", Hold, deck("eject"), 1000);
    b.key("BROWSE PREMUTO", Plain, djing("browse_panel"));
    b.key("BROWSE PREMUTO", Shift, djing("browse_enter"));
    b.key("MAGIC", Plain, djing("stem_eq_all"));
    b.key("SENSORE AIR", Plain, djing("fx_amount_all"));
    b.key("SENSORE AIR", Shift, djing("fx_second_all"));
    b.key("JOG", Shift, djing("fx_second1"));
    // LISTEN su VirtualDJ passa da A a C e da B a D; il preascolto resta con Shift
    b.key("LISTEN", Plain, djing("controller_switch1"));
    b.key("LISTEN", Shift, deck("pfl"));
    b.key("CUFFIA CUE", Plain, djing("waves_off"));
    b.key("CUFFIA MIX", Plain, djing("waves_on"));
    b.key("PAD SAMPLE 1", Plain, deck("page_pad_4"));
    b.key("PAD SAMPLE 1", Hold, deck("page_pad_8"));
    b.key("PAD SAMPLE 2", Plain, deck("page_pad_7"));
    b.key("PAD SAMPLE 3", Plain, deck("beatjump_4_backward"));
    b.key("PAD SAMPLE 4", Plain, deck("beatjump_4_forward"));
    b.key("PAD SAMPLE 1", Shift, djing("sample_5"));
    b.key("PAD SAMPLE 2", Shift, djing("sample_7"));
    b.key("PAD SAMPLE 3", Shift, djing("sample_6"));
    b.key("PAD SAMPLE 4", Shift, djing("sample_8"));

    const ConfigKey on = djing("light_on");
    constexpr bool kBlink = true;
    b.light("PLAY", deck("play_light"));
    for (const char* row : {"FX 1", "FX 2", "FX 5", "FX 6", "FX 8", "PAD SAMPLE 3", "PAD SAMPLE 4", "MAGIC"}) {
        b.light(row, on, 0, kBlink);
    }
    b.light("FX 3", ConfigKey(kUnit, QStringLiteral("group_[Channel1]_enable")));
    b.light("FX 4", deck("keylock"));
    b.light("FX 7", deck("beatloop_activate"));
    b.light("PAD SAMPLE 2", deck("page_pad_7"));
    b.light("FILTRO", djing("controller_filter1"));
    b.light("VINYL", djing("vinyl_light"));
    b.light("REC", djing("slip_all"));
    const char* const beats[4] = {"BATTITO 1", "BATTITO 2", "BATTITO 3", "BATTITO 4"};
    for (int beat = 0; beat < 4; ++beat) {
        b.light(beats[beat], deck("beat_in_bar"), beat + 1);
    }
    return b.keys;
}

} // namespace

QStringList readyMappings() {
    return {QStringLiteral("2026"), QStringLiteral("Djing")};
}

KeyMap readyMapping(const QString& name) {
    static const KeyMap kMapping2026 = mapping2026();
    return name == QLatin1String("2026") ? kMapping2026 : KeyMap();
}

QString sourceName(const ConfigKey& control, double equals, bool light) {
    const int deck = deckOf(control);
    const ConfigKey first = deck > 1 ? onDeck(control, deck, 1) : control;
    for (const Action& action : light ? lightSources() : actions()) {
        if (action.control == first && action.equals == equals) {
            return action.name;
        }
    }
    return {};
}

} // namespace djing
