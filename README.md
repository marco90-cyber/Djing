# Djing

Software DJ per Windows, in italiano, con 2 o 4 deck. È basato su [Mixxx](https://mixxx.org) (licenza GPL-2.0 o successiva) e non è affiliato al progetto Mixxx.

## Cosa contiene

- `skin/Djing`: la console, generata da `tools/gen_skin.py`
- `src`: tema scuro dell'app e finestra delle impostazioni a gruppi
- `defaults`: effetti caricati al primo avvio
- `controllers`: mappatura per Hercules DJControl AIR+
- `tools/apply.py`: applica Djing al sorgente ufficiale di Mixxx indicato in `MIXXX_VERSION`
- `.github/workflows/build.yml`: compila per Windows e crea l'installer nelle Release

## Funzioni principali

- 2 o 4 deck, forma d'onda per frequenza, onde affiancate e piatti facoltativi
- Hot cue, loop, loop roll, beat jump a misura, slip, censura, reverse, cambio e accordo del tono
- VINYL o JOG per ogni deck, crossfader normale, scratch o invertito
- 3 effetti assegnabili a ogni deck o al master, filtro per deck, 8 campioni
- Correzione della griglia dei battiti, stem (con file già separati), automix, registrazione

Le scelte che si fanno una volta sola (vinyl o jog, curva e verso del crossfader, cuffia divisa, pad avanzati, parti da mostrare) sono nel pannello **Impostazioni** della console. Da lì il tasto **Tutte le impostazioni** apre la finestra completa: Suona, Musica, Attrezzatura, In pista.

## Trucchi

- Clic su ALTI, MEDI o BASSI: toglie quella banda, un altro clic la rimette
- Clic destro su una manopola o un fader: torna al valore di partenza
- Clic destro su un campione: carica il brano selezionato
- Il tempo rimanente diventa rosso quando il brano sta per finire

## Provarlo subito dentro Mixxx

1. Copia `skin/Djing` in `%LOCALAPPDATA%\Mixxx\skins` e i file di `controllers` in `%LOCALAPPDATA%\Mixxx\controllers`.
2. In Mixxx apri Preferenze > Interfaccia e scegli la skin Djing.
3. Nei tre riquadri in alto scegli gli effetti: Echo, Flanger e Filter. In Djing sono già pronti.

## Nuova versione

Cambia il numero in `VERSION` su `main`: la build parte da sola.
