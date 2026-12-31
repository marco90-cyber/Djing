#pragma once

// Cosa c'è sul controller e cosa gli si può far fare, con nomi leggibili.
// Licenza: GPL-2.0-or-later

#include <QString>
#include <vector>

#include "djing/controller/keyassign.h"

namespace djing {

/// Un'azione da assegnare. I comandi dei deck sono scritti per il deck A.
struct Action {
    QString group; // titolo nell'elenco
    QString name;
    ConfigKey control;
    bool knob = false; // per manopole e cursori
    bool light = false; // ha uno stato, quindi può accendere una luce
    double equals = 0;  // la luce si accende solo a questo valore; 0 = quando è acceso
    bool side = true;   // cambia con il deck
};

const std::vector<Action>& actions();
/// Le voci per le luci: gli stati dei comandi, il battito, sempre accesa o spenta.
const std::vector<Action>& lightSources();
/// Il nome di un comando, vuoto se non è nell'elenco.
QString sourceName(const ConfigKey& control, double equals = 0, bool light = false);

/// Una riga dell'elenco dei tasti: vale per i due lati insieme.
struct ControlRow {
    QString name;
    PhysicalKey left;  // unico, per i tasti che non hanno un lato
    PhysicalKey right;
    PhysicalKey shiftLeft; // non valido se con Shift non c'è niente da assegnare
    PhysicalKey shiftRight;
    QString usual; // cosa fa di serie
    QString usualShift;
    bool light = false;
    bool fixed = false; // jog e rotella
};

/// I tasti dell'AIR+; per gli altri controller è vuoto.
const std::vector<ControlRow>& airPlusRows();

/// Le mappature già pronte.
QStringList readyMappings();
KeyMap readyMapping(const QString& name);

} // namespace djing
