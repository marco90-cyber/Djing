#include "djing/deck/deckextras.h"

#include <cmath>

#include "control/controlobject.h"
#include "control/controlpotmeter.h"
#include "control/controlpushbutton.h"
#include "moc_deckextras.cpp"

namespace djing {

namespace {

const QString kGroup = QStringLiteral("[Djing]");
constexpr int kIntervalMillis = 40;

QString channel(int deck) {
    return QStringLiteral("[Channel%1]").arg(deck);
}

/// Senza avvisi: all'avvio certi comandi della grafica non ci sono ancora.
ControlObject* find(const ConfigKey& key) {
    return key.isValid() ? ControlObject::getControl(key, ControlFlag::NoWarnIfMissing) : nullptr;
}

double get(const ConfigKey& key) {
    auto* pControl = find(key);
    return pControl ? pControl->get() : 0;
}

void set(const ConfigKey& key, double value) {
    if (auto* pControl = find(key)) {
        pControl->set(value);
    }
}

double parameter(const ConfigKey& key) {
    auto* pControl = find(key);
    return pControl ? pControl->getParameter() : 0;
}

void setParameter(const ConfigKey& key, double value) {
    if (auto* pControl = find(key)) {
        pControl->setParameterFrom(value);
    }
}

void change(ControlObject* pControl, double value) {
    if (pControl->get() != value) {
        pControl->forceSet(value);
    }
}

} // namespace

DeckExtras::DeckExtras(QObject* pParent)
        : QObject(pParent) {
    state("light_on", 1);
    state("light_off");
    state("nothing");
    m_pSlipLight = state("slip_light");
    m_pVinylLight = state("vinyl_light");
    m_pStemEqLight = state("stem_eq_light");
    for (int side = 0; side < 2; ++side) {
        m_pSide[side] = state(side ? "controller_cd2" : "controller_cd1");
    }

    for (int number = 1; number <= kDecks; ++number) {
        auto pDeck = std::make_unique<Deck>();
        const QString group = channel(number);
        pDeck->pAmount = std::make_unique<ControlPotmeter>(
                ConfigKey(kGroup, QStringLiteral("fx_amount%1").arg(number)));
        pDeck->pSecond = std::make_unique<ControlPotmeter>(
                ConfigKey(kGroup, QStringLiteral("fx_second%1").arg(number)));
        connect(pDeck->pAmount.get(), &ControlObject::valueChanged, this, [this, number](double value) {
            setParameter(amountKey(number), value);
        });
        connect(pDeck->pSecond.get(), &ControlObject::valueChanged, this, [this, number](double value) {
            setParameter(secondKey(number), value);
        });
        pDeck->pBar = std::make_unique<ControlObject>(ConfigKey(group, QStringLiteral("beat_in_bar")));
        pDeck->pPlayLight = std::make_unique<ControlObject>(ConfigKey(group, QStringLiteral("play_light")));
        for (int pad = 0; pad < kPads; ++pad) {
            pDeck->pads[pad] = std::make_unique<ControlPushButton>(
                    ConfigKey(group, QStringLiteral("page_pad_%1").arg(pad + 1)));
            pDeck->padLights[pad] = std::make_unique<ControlObject>(
                    ConfigKey(group, QStringLiteral("page_pad_%1_light").arg(pad + 1)));
            connect(pDeck->pads[pad].get(), &ControlObject::valueChanged, this, [this, number, pad](double value) {
                pressPad(number, pad, value > 0);
            });
        }
        m_decks.push_back(std::move(pDeck));
    }
    m_pAmountAll = std::make_unique<ControlPotmeter>(ConfigKey(kGroup, QStringLiteral("fx_amount_all")));
    m_pSecondAll = std::make_unique<ControlPotmeter>(ConfigKey(kGroup, QStringLiteral("fx_second_all")));
    connect(m_pAmountAll.get(), &ControlObject::valueChanged, this, [this](double value) {
        for (int number = 1; number <= kDecks; ++number) {
            setParameter(amountKey(number), value);
        }
    });
    connect(m_pSecondAll.get(), &ControlObject::valueChanged, this, [this](double value) {
        for (int number = 1; number <= kDecks; ++number) {
            setParameter(secondKey(number), value);
        }
    });

    button("slip_all", [this] {
        const double on = m_pSlipLight->get() > 0 ? 0 : 1;
        for (int number = 1; number <= kDecks; ++number) {
            set(ConfigKey(channel(number), QStringLiteral("slip_enabled")), on);
        }
    });
    button("stem_eq_all", [this] {
        const double on = m_pStemEqLight->get() > 0 ? 0 : 1;
        for (int number = 1; number <= kDecks; ++number) {
            set(ConfigKey(channel(number), QStringLiteral("stem_eq")), on);
        }
    });
    button("head_cue", [] {
        set(ConfigKey(QStringLiteral("[Master]"), QStringLiteral("headMix")), -1);
    });
    button("head_mix", [] {
        set(ConfigKey(QStringLiteral("[Master]"), QStringLiteral("headMix")), 0);
    });
    button("waves_on", [] {
        set(ConfigKey(kGroup, QStringLiteral("parallel")), 1);
    });
    button("waves_off", [] {
        set(ConfigKey(kGroup, QStringLiteral("parallel")), 0);
    });
    // [Library],focused_widget: 2 le cartelle, 3 l'elenco dei brani
    static const ConfigKey kFocus(QStringLiteral("[Library]"), QStringLiteral("focused_widget"));
    button("browse_panel", [] {
        set(kFocus, get(kFocus) == 2 ? 3 : 2);
    });
    button("browse_enter", [] {
        const ConfigKey action(QStringLiteral("[Library]"),
                get(kFocus) == 3 ? QStringLiteral("AutoDjAddBottom") : QStringLiteral("GoToItem"));
        set(action, 1);
        set(action, 0);
    });

    m_timer.setInterval(kIntervalMillis);
    connect(&m_timer, &QTimer::timeout, this, &DeckExtras::update);
    m_timer.start();
}

DeckExtras::~DeckExtras() = default;

ControlObject* DeckExtras::state(const char* item, double value) {
    m_controls.push_back(std::make_unique<ControlObject>(ConfigKey(kGroup, QString::fromLatin1(item))));
    m_controls.back()->set(value);
    return m_controls.back().get();
}

void DeckExtras::button(const char* item, std::function<void()> action) {
    auto pButton = std::make_unique<ControlPushButton>(ConfigKey(kGroup, QString::fromLatin1(item)));
    connect(pButton.get(), &ControlObject::valueChanged, this, [action = std::move(action)](double value) {
        if (value > 0) {
            action();
        }
    });
    m_controls.push_back(std::move(pButton));
}

ConfigKey DeckExtras::amountKey(int deck) const {
    // gli effetti che prendono il posto del brano hanno la loro manopola, Echo e Riverbero il mix
    return get(ConfigKey(kGroup, QStringLiteral("fx_full%1").arg(deck))) > 0
            ? ConfigKey(QStringLiteral("[EffectRack1_EffectUnit%1_Effect1]").arg(deck), QStringLiteral("meta"))
            : ConfigKey(QStringLiteral("[EffectRack1_EffectUnit%1]").arg(deck), QStringLiteral("mix"));
}

ConfigKey DeckExtras::secondKey(int deck) const {
    return ConfigKey(QStringLiteral("[EffectRack1_EffectUnit%1_Effect1]").arg(deck), QStringLiteral("parameter2"));
}

QString DeckExtras::openPage(int deck) const {
    if (deck <= 2) { // C e D non hanno pagine: valgono i cue
        for (const char* page : {"loop", "roll", "slice", "stem", "stemfx", "note", "jump", "extra", "grid"}) {
            const QString name = QString::fromLatin1(page);
            if (get(ConfigKey(kGroup, QStringLiteral("pad_%1%2").arg(name).arg(deck))) > 0) {
                return name;
            }
        }
    }
    return QStringLiteral("cue");
}

ConfigKey DeckExtras::padControl(int deck, const QString& page, int pad) const {
    const QString group = channel(deck);
    const QString unit = QStringLiteral("[EffectRack1_EffectUnit%1]").arg(deck);
    // le stesse pagine, nello stesso ordine, di tools/gen_skin.py
    static const char* const kLoops[] = {"0.25", "0.5", "1", "2", "4", "8", "16", "32"};
    static const char* const kRolls[] = {"0.0625", "0.125", "0.25", "0.5", "1", "2", "4", "8"};
    static const char* const kJumps[] = {"32_backward", "16_backward", "4_backward", "1_backward", "1_forward", "4_forward", "16_forward", "32_forward"};
    static const char* const kExtra[] = {"reverseroll", "reverse", "spinback", "brake", "pitch_down", "pitch_up", "sync_key", "reset_key"};
    static const char* const kGrid[] = {"beats_translate_curpos", "bar_here", "beats_translate_earlier", "beats_translate_later", "beats_translate_half", "beats_translate_match_alignment", "beats_adjust_slower", "beats_adjust_faster"};
    static const char* const kPresets[] = {"stems_only_vocals", "stems_no_vocals", "stems_only_drums", "stems_all"};
    const auto open = [&page](const char* name) {
        return page == QLatin1String(name);
    };
    const auto text = [](const char* value) {
        return QString::fromLatin1(value);
    };
    if (open("loop")) {
        return ConfigKey(group, QStringLiteral("beatloop_%1_toggle").arg(text(kLoops[pad])));
    }
    if (open("roll")) {
        return ConfigKey(group, QStringLiteral("beatlooproll_%1_activate").arg(text(kRolls[pad])));
    }
    if (open("slice")) {
        return ConfigKey(group, QStringLiteral("slice_%1").arg(pad + 1));
    }
    if (open("stem")) {
        return pad < 4 ? ConfigKey(QStringLiteral("[Channel%1_Stem%2]").arg(deck).arg(pad + 1), QStringLiteral("mute"))
                       : ConfigKey(group, text(kPresets[pad - 4]));
    }
    if (open("stemfx")) {
        return pad < 4 ? ConfigKey(unit, QStringLiteral("group_[Channel%1_Stem%2]_enable").arg(deck).arg(4 - pad))
                       : ConfigKey();
    }
    if (open("note")) {
        return ConfigKey(group, QStringLiteral("note_%1").arg(pad + 1));
    }
    if (open("jump")) {
        return ConfigKey(group, QStringLiteral("beatjump_") + text(kJumps[pad]));
    }
    if (open("extra")) {
        return ConfigKey(group, text(kExtra[pad]));
    }
    if (open("grid")) {
        return ConfigKey(group, text(kGrid[pad]));
    }
    return ConfigKey(group, QStringLiteral("hotcue_%1_activate").arg(pad + 1));
}

void DeckExtras::pressPad(int deck, int pad, bool down) {
    ConfigKey& pressed = m_decks[deck - 1]->pressed[pad];
    if (down) {
        pressed = padControl(deck, openPage(deck), pad);
    }
    // il rilascio va allo stesso comando, anche se intanto è cambiata la pagina
    if (auto* pControl = find(pressed)) {
        pControl->setValueFromMidi(down ? MidiOpCode::NoteOn : MidiOpCode::NoteOff, down ? 127 : 0);
    }
    if (!down) {
        pressed = ConfigKey();
    }
}

void DeckExtras::update() {
    bool slip = false;
    bool stemEq = false;
    for (int number = 1; number <= kDecks; ++number) {
        Deck& deck = *m_decks[number - 1];
        const QString group = channel(number);
        const auto value = [&group](const char* item) {
            return get(ConfigKey(group, QString::fromLatin1(item)));
        };
        if (std::abs(deck.pAmount->get() - parameter(amountKey(number))) > 0.001) {
            deck.pAmount->set(parameter(amountKey(number)));
        }
        if (std::abs(deck.pSecond->get() - parameter(secondKey(number))) > 0.001) {
            deck.pSecond->set(parameter(secondKey(number)));
        }
        const int slice = static_cast<int>(value("slice_now"));
        change(deck.pBar.get(), slice > 0 ? (slice - 1) % 4 + 1 : 0);
        change(deck.pPlayLight.get(), value("track_loaded") <= 0 ? 0 : value("play") > 0 ? 1 : 2);
        const QString page = openPage(number);
        for (int pad = 0; pad < kPads; ++pad) {
            ConfigKey control = padControl(number, page, pad);
            if (control.item.startsWith(QLatin1String("hotcue_"))) {
                control.item = QStringLiteral("hotcue_%1_status").arg(pad + 1);
            } else if (control.item.startsWith(QLatin1String("beatloop_"))) {
                control.item.replace(QLatin1String("_toggle"), QLatin1String("_enabled"));
            }
            // 1 e basta: il 2 di un cue non deve far lampeggiare
            change(deck.padLights[pad].get(), control.isValid() && get(control) > 0 ? 1 : 0);
        }
        slip = slip || value("slip_enabled") > 0;
        stemEq = stemEq || value("stem_eq") > 0;
    }
    if (std::abs(m_pAmountAll->get() - m_decks[0]->pAmount->get()) > 0.001) {
        m_pAmountAll->set(m_decks[0]->pAmount->get());
    }
    if (std::abs(m_pSecondAll->get() - m_decks[0]->pSecond->get()) > 0.001) {
        m_pSecondAll->set(m_decks[0]->pSecond->get());
    }
    change(m_pSlipLight, slip ? 1 : 0);
    change(m_pStemEqLight, stemEq ? 1 : 0);
    change(m_pVinylLight, slip ? 2 : get(ConfigKey(kGroup, QStringLiteral("vinyl"))) > 0 ? 1 : 0);
    for (int side = 0; side < 2; ++side) {
        const bool second = get(ConfigKey(kGroup, QStringLiteral("controller_deck%1").arg(side + 1))) > 2;
        if (second && m_pSide[side]->get() == 0) {
            // passando a C o D dal controller i due deck in più devono vedersi
            set(ConfigKey(QStringLiteral("[Skin]"), QStringLiteral("show_4decks")), 1);
        }
        change(m_pSide[side], second ? 1 : 0);
    }
}

} // namespace djing
