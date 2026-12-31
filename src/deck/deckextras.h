#pragma once

// Comandi in più, pensati per il controller: i pad della pagina aperta, quanto effetto, lo slip
// di tutti i deck, le luci con tre stati (spenta, accesa, lampeggia).
// Licenza: GPL-2.0-or-later

#include <QObject>
#include <QTimer>
#include <functional>
#include <memory>
#include <vector>

#include "preferences/configobject.h"

class ControlObject;
class ControlPotmeter;
class ControlPushButton;

namespace djing {

class DeckExtras : public QObject {
    Q_OBJECT
  public:
    explicit DeckExtras(QObject* pParent = nullptr);
    ~DeckExtras() override;

  private:
    static constexpr int kDecks = 4;
    static constexpr int kPads = 8;

    struct Deck {
        std::unique_ptr<ControlPotmeter> pAmount; // quanto effetto: segue la manopola giusta
        std::unique_ptr<ControlPotmeter> pSecond; // seconda regolazione dell'effetto
        std::unique_ptr<ControlObject> pBar;
        std::unique_ptr<ControlObject> pPlayLight;
        std::unique_ptr<ControlPushButton> pads[kPads];
        std::unique_ptr<ControlObject> padLights[kPads];
        ConfigKey pressed[kPads];
    };

    void update();
    ConfigKey amountKey(int deck) const;
    ConfigKey secondKey(int deck) const;
    QString openPage(int deck) const;
    /// Il comando del pad in quella pagina.
    ConfigKey padControl(int deck, const QString& page, int pad) const;
    void pressPad(int deck, int pad, bool down);
    void button(const char* item, std::function<void()> action);
    ControlObject* state(const char* item, double value = 0);

    std::vector<std::unique_ptr<Deck>> m_decks;
    std::vector<std::unique_ptr<ControlObject>> m_controls;
    std::unique_ptr<ControlPotmeter> m_pAmountAll;
    std::unique_ptr<ControlPotmeter> m_pSecondAll;
    ControlObject* m_pSlipLight;
    ControlObject* m_pVinylLight;
    ControlObject* m_pStemEqLight;
    ControlObject* m_pSide[2];
    QTimer m_timer;
};

} // namespace djing
