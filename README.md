# Djing

Software DJ per Windows, in italiano, con 2 o 4 deck. È basato su [Mixxx](https://mixxx.org) (licenza GPL-2.0 o successiva) e non è affiliato al progetto Mixxx.

## Funzioni principali

**Deck**
- 2 o 4 deck, forma d'onda per frequenza, onde affiancate e piatti facoltativi
- SYNC copia una volta i BPM dell'altro deck e resta acceso finché sono uguali; ALLINEA mette a tempo le battute; la barretta accanto dice se sei in anticipo o in ritardo
- Velocità ±8, 16, 24, 32, 50 o 100% per ogni deck, con il tasto 0 per tornare all'originale
- Hot cue, loop, loop roll, slicer, salti, slip, censura, reverse, giro indietro, freno, cambio e accordo del tono, cue 1 suonato in 8 note
- ‹ › accanto alla barretta spostano un poco il brano: tenuti premuti mentre suona, a piccoli passi quando è fermo
- Loop a mano con IN e OUT nella pagina LOOP; velocità di precisione con − e +; griglia da correggere, copiare e bloccare
- Slip: finito lo scratch, il loop o il reverse il brano riprende da solo dove sarebbe arrivato
- Partenza automatica sulla prossima frase dell'altro deck (tasto destro su Play)
- Conto alla rovescia in battute verso il prossimo cue
- Intro, groove, salita, drop, break e finale riconosciuti da soli e colorati sotto l'onda intera, con le battute che mancano alla parte successiva
- Le righe sull'onda dicono dove sei: sottili i battiti, chiare le battute, gialle le frasi di 4 battute. Se il conto parte dal punto sbagliato, UNO nella pagina GRIGLIA lo mette a posto

**Stem**
- Voce, batteria, basso e strumenti separati dal deck, con la scheda video (DirectML) o con il processore
- Il brano continua a suonare mentre si calcolano; il risultato si salva, quindi ogni brano si calcola una volta sola
- Partono da soli quando carichi un brano ed entrano nel deck appena pronti, anche mentre suona, senza interrompere il suono (si spegne in IMPOSTAZIONI)
- Lo spazio occupato ha un massimo (20 GB, si cambia in Tutte le impostazioni, Stem): si tolgono quelli che non usi da più tempo
- Muti, solo voce, senza voce, solo batteria, effetti su un solo stem, equalizzatore che regola voce, strumenti e ritmo

**Effetti e campioni**
- Un effetto per ogni deck (A, B, C, D), anche su un solo stem, scelto dal menu o con le frecce, con tutte le regolazioni a vista
- L'effetto prende il posto del brano: sotto non resta il suono pulito
- Freno e Giro indietro fermano davvero il deck; Echo Out e Filtro a tempo possono farlo alla fine
- Effetti a tempo di Djing: Echo Out, Freno, Giro indietro, Filtro a tempo, Griglia, Pompa, Salita
- 8 campioni, da accendere in IMPOSTAZIONI; CATTURA ci mette il loop o le ultime battute del deck

**Libreria e aiuti**
- Anteprima: il tasto con la cuffia accanto a Cerca fa sentire in cuffia il brano scelto senza metterlo in un deck
- Cartelle: l'albero delle cartelle con la musica, con il numero dei brani. Tasto destro per aggiungerne, aggiornare o togliere; si trascinano anche da Esplora file
- BPM e tonalità dei brani nuovi si calcolano da soli quando nessun deck suona
- ADATTI: i brani della libreria con un punteggio da 0 a 100 e il motivo, in base a tonalità, BPM e brani già suonati
- Hercules DJControl AIR+ pronto appena lo colleghi, anche a Djing aperto; se manca il driver o lo usa un altro programma, un messaggio lo dice
- Finestra dei tasti (IMPOSTAZIONI, TASTI AIR+): l'elenco di tutti i tasti, manopole e luci con la loro azione, anche con Shift premuto o tenuti premuti. Premi un tasto sul controller e si seleziona da solo; a destra scegli l'azione, o la prendi dallo schermo col contagocce
- Anche le luci si scelgono: cosa mostrano, se lampeggiano, o spente
- Più mappature con nome: di serie "2026" (come VirtualDJ) e "Djing"
- Clic su FILTRO: cambia l'effetto della manopola (Eco, Riverbero, Flanger, Crush)
- Risonanza del filtro regolabile in IMPOSTAZIONI
- Automatismi facoltativi: BPM, tonalità, cuffia ed effetti al caricamento, Play a tempo, partenza col fader
- Facoltativi, in IMPOSTAZIONI: microfono con la musica che si abbassa da sola, lato del crossfader per ogni deck, carico del PC, copertina grande
- Limitatore sull'uscita: se alzi troppo, il suono e la registrazione non gracchiano
- TASTIERA, in IMPOSTAZIONI: il disegno di tutti i tasti del computer che comandano i deck
- Grandezza: la console si regola sullo schermo, oppure la scegli tu (da 100 a 150%)
- Copia della libreria ogni giorno: se si rovina, Djing propone di rimettere l'ultima buona
- AGGIORNA compare in alto quando esce una versione nuova
- Automix con MIX ORA, registrazione

Le scelte che si fanno una volta sola sono nel pannello **Impostazioni** della console. Da lì il tasto **Tutte le impostazioni** apre la finestra completa: Suona, Musica, Attrezzatura, In pista.

## Trucchi

- Clic su ALTI, MEDI o BASSI: toglie quella banda, un altro clic la rimette
- Clic destro su una manopola o un fader: torna al valore di partenza
- Clic destro su un campione: carica il brano selezionato, o lo svuota se è pieno
- Clic su una parte del brano: salta lì. Clic destro: cambia nome, unisci, o metti un cue colorato su ogni parte
- Doppio clic su un brano di ADATTI: lo carica nel deck libero
- Il tempo rimanente diventa rosso quando il brano sta per finire

## Cosa contiene il progetto

- `skin/Djing`: la console, generata da `tools/gen_skin.py`
- `src`: tema e impostazioni, `effects` (effetti a tempo), `stems` (il programma `djing-stems`, con ONNX Runtime), `library` (cartelle), `controller` (l'AIR+ riconosciuto da solo, tasti riassegnati), `deck` (stem, slicer, parti del brano, brani adatti, automatismi), `engine` (limitatore), `app` (copie della libreria, grandezza, versioni nuove, tastiera)
- `defaults`: effetti caricati al primo avvio
- `controllers`: mappatura per Hercules DJControl AIR+ (in Djing si accende da sola)
- `tools/apply.py`: applica Djing al sorgente ufficiale di Mixxx indicato in `MIXXX_VERSION`
- `.github/workflows/build.yml`: compila per Windows, prova l'installer e lo pubblica nelle Release

## Provarlo subito dentro Mixxx

1. Copia `skin/Djing` in `%LOCALAPPDATA%\Mixxx\skins` e i file di `controllers` in `%LOCALAPPDATA%\Mixxx\controllers`.
2. In Mixxx apri Preferenze > Interfaccia e scegli la skin Djing.
3. Nei riquadri in alto scegli l'effetto di ogni deck. In Djing sono già pronti.

## Nuova versione

Cambia il numero in `VERSION` su `main`: la build parte da sola.
