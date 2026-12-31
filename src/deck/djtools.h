#pragma once

// Strumenti dei deck: slicer, note dal cue, giro indietro e freno, partenza sulla
// frase, automatismi e controllo degli stem con l'equalizzatore.
// Licenza: GPL-2.0-or-later

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <array>
#include <memory>
#include <vector>

#include "preferences/usersettings.h"

class BaseTrackPlayer;
class ControlObject;
class ControlPotmeter;
class ControlProxy;
class ControlPushButton;
class EffectsManager;
class PlayerManager;

namespace djing {

class DjTools : public QObject {
    Q_OBJECT
  public:
    DjTools(UserSettingsPointer pConfig,
            PlayerManager* pPlayerManager,
            EffectsManager* pEffectsManager,
            QObject* pParent = nullptr);
    ~DjTools() override;

    struct Option {
        const char* key;
        const char* title;
    };
    /// Automatismi mostrati nelle impostazioni, tutti spenti in partenza.
    static const std::vector<Option>& options();

  private:
    enum class Spin { None,
        Back,
        Brake };
    struct Deck {
        int number = 0;
        QString group;
        BaseTrackPlayer* pPlayer = nullptr;
        std::vector<std::unique_ptr<ControlPushButton>> buttons;
        std::unique_ptr<ControlPushButton> pPhrase;
        std::unique_ptr<ControlPushButton> pStemEq;
        std::array<std::unique_ptr<ControlPotmeter>, 3> stemKnobs;
        std::unique_ptr<ControlObject> pSlice;
        std::unique_ptr<ControlProxy> pPlay;
        std::unique_ptr<ControlProxy> pVolume;
        double lastVolume = 0;
        int slicePad = -1;
        int nudgeStep = 0; // brano fermo: verso in cui si sposta finché si tiene premuto
        int nudgeWait = 0;
        QElapsedTimer nudgeTime;
        bool phraseSoon = false;
        Spin spin = Spin::None;
        double spinFrom = 1; // velocità di partenza
        double spinSeconds = 1;
        double spinCurve = 1;
        std::unique_ptr<ControlPushButton> pFilterEffect; // quale effetto ha la manopola Filtro
        QString filterId; // effetto della manopola Filtro
        // effetto del deck: ogni deck ha la sua unità
        std::unique_ptr<ControlObject> pEffectFull;
        QString effectId;
        bool effectOn = false;
        double effectBeats = 0; // battute passate dall'accensione
        QElapsedTimer effectTime;
        QElapsedTimer spinTime;
    };

    void addDecks();
    ControlPushButton* button(Deck& deck, const QString& name, std::function<void(bool)> action);
    double value(const Deck& deck, const char* name) const;
    void set(const Deck& deck, const char* name, double v) const;
    void trigger(const Deck& deck, const char* name) const;
    bool option(const char* key) const;
    const Deck* playingOther(const Deck& deck) const;

    void slice(Deck& deck, int pad, bool pressed);
    void nudge(Deck& deck, int direction, bool pressed);
    void moveBy(Deck& deck, double seconds);
    void playNote(Deck& deck, int semitones);
    void startSpin(Deck& deck, Spin spin, double seconds, double strength);
    void stopSpin(Deck& deck, bool stopTrack);
    void updateEffect(Deck& deck);
    void applyResonance(Deck& deck);
    void loadFilterEffect(Deck& deck, int index);
    void setEffect(Deck& deck, bool on);
    double effectValue(const Deck& deck, const char* name) const;
    void updateSpin(Deck& deck);
    void updatePhrase(Deck& deck);
    void updateSlice(Deck& deck);
    void applyStemEq(Deck& deck);
    void capture(Deck& deck);
    void playSample(int sampler);
    void changeSample(int sampler);
    void trackLoaded(Deck& deck);
    void playChanged(Deck& deck, bool play);
    void volumeChanged(Deck& deck, double volume);

    UserSettingsPointer m_pConfig;
    PlayerManager* m_pPlayerManager;
    EffectsManager* m_pEffectsManager;
    std::vector<std::unique_ptr<Deck>> m_decks;
    std::vector<std::unique_ptr<ControlPushButton>> m_samplePads;
    std::unique_ptr<ControlPushButton> m_pResonanceOn; // la manopola Filtro fischia o no
    std::unique_ptr<ControlPotmeter> m_pResonance;     // e quanto, da 0 a 1
    QTimer m_timer;
};

} // namespace djing
