// Hercules DJControl AIR+ per Djing / Mixxx (2.4 o successivo)
// Codici MIDI dal documento Hercules "DJCAir+ - Technical specifications & MIDI Mapping".
// Licenza: GPL-2.0-or-later
var AirPlus = {};

// ---------------------------------------------------------------- IMPOSTAZIONI
AirPlus.jogSteps = 750;        // passi per giro: piu' basso = scratch piu' veloce
AirPlus.rpm = 33 + 1 / 3;
AirPlus.bendScale = 0.15;      // forza della jog quando rallenta o accelera il brano
AirPlus.seekScale = 0.0004;    // velocita' di ricerca con Shift + jog
AirPlus.samplePads = "hotcue"; // pad in modalita' Sample: "hotcue" (5-8) oppure "sampler"
AirPlus.airMode = "filter";    // sensore AIR all'avvio: "filter" (filtro) oppure "effect" (effetto)

// ----------------------------------------------------------------------- STATO
AirPlus.group = ["[Channel1]", "[Channel2]"]; // deck comandati dal lato A e dal lato B
AirPlus.shift = [false, false];
AirPlus.coasting = [0, 0];        // ultimo movimento della jog lasciata girare con lo slip acceso
AirPlus.knobFilter = [false, false];          // manopola Gain usata come Filtro
AirPlus.vinyl = true;                         // true = VINYL (scratch), false = JOG
AirPlus.vinylLinked = false;                  // vero se c'e' la grafica Djing
AirPlus.air = false;
AirPlus.airSides = [0, 1];                     // deck mossi dal sensore: tutti e due, o uno solo
AirPlus.airSaved = [];                         // valori da rimettere quando si spegne
AirPlus.beat = [0, 0];
AirPlus.msb = {};
AirPlus.hasLsb = {};
AirPlus.connections = [[], []];

AirPlus.loopSizes = [1, 2, 4, 8];
AirPlus.led = { // note dei LED: [lato A, lato B]
    fx: [0x01, 0x1C], play: [0x11, 0x2C], cue: [0x12, 0x2D], sync: [0x13, 0x2E],
    filter: [0x17, 0x32], listen: [0x19, 0x34], hotcue: [0x44, 0x4C], sample: [0x48, 0x50],
    beat: [0x54, 0x58],
};
AirPlus.knobs = { // CC: [lato, funzione]
    0x02: [0, "volume"], 0x04: [0, "rate"], 0x05: [0, "high"], 0x06: [0, "mid"],
    0x07: [0, "low"], 0x08: [0, "gain"],
    0x09: [1, "volume"], 0x0A: [1, "rate"], 0x0B: [1, "high"], 0x0C: [1, "mid"],
    0x0D: [1, "low"], 0x0E: [1, "gain"],
};
AirPlus.gainCc = [0x08, 0x0E];

// ----------------------------------------------------------------------- AIUTI
AirPlus.light = function(note, on) {
    midi.sendShortMsg(0x90, note, on ? 0x7F : 0x00);
};
AirPlus.toggle = function(group, key) {
    engine.setValue(group, key, engine.getValue(group, key) > 0 ? 0 : 1);
};
AirPlus.deckNumber = function(side) {
    return parseInt(AirPlus.group[side].replace(/\D/g, ""), 10);
};
AirPlus.unit = function(n) {
    return `[EffectRack1_EffectUnit${n}]`;
};
AirPlus.slot = function(n) {
    return `[EffectRack1_EffectUnit${n}_Effect1]`;
};
AirPlus.relative = function(value) { // 01-3F avanti, 7F-40 indietro
    return value < 0x40 ? value : value - 0x80;
};
AirPlus.target = function(cc) {
    if (cc === 0x01) { return ["[Master]", "crossfader"]; }
    const [side, name] = AirPlus.knobs[cc];
    const g = AirPlus.group[side];
    const stem = {high: "stem_vocal", mid: "stem_music", low: "stem_beat"}[name];
    if (stem && engine.getValue(g, "stem_eq") > 0) { return [g, stem]; } // tasto STEM del mixer
    const eq = `[EqualizerRack1_${g}_Effect1]`;
    switch (name) {
    case "high": return [eq, "parameter3"];
    case "mid": return [eq, "parameter2"];
    case "low": return [eq, "parameter1"];
    case "gain": return AirPlus.knobFilter[side] ? [`[QuickEffectRack1_${g}]`, "super1"] : [g, "pregain"];
    default: return [g, name];
    }
};
// Evita i salti: il comando riparte solo quando raggiunge il valore a schermo.
AirPlus.catchUp = function(cc) {
    const [group, key] = AirPlus.target(cc);
    engine.softTakeover(group, key, true);
    engine.softTakeoverIgnoreNextValue(group, key);
};

// -------------------------------------------------------------- AVVIO E USCITA
AirPlus.allOff = function() {
    for (let n = 0x01; n <= 0x5B; n++) { AirPlus.light(n, false); }
};
AirPlus.init = function() {
    AirPlus.allOff();
    AirPlus.linkVinyl();
    AirPlus.updateHeadLeds();
    AirPlus.connectSide(0);
    AirPlus.connectSide(1);
    if (AirPlus.vinylLinked) { // funzioni di questo script che in Djing si danno a qualunque tasto
        for (const side of [0, 1]) {
            engine.makeConnection("[Djing]", `controller_switch${side + 1}`, (v) => { if (v > 0) { AirPlus.switchDeck(side); } });
            engine.makeConnection("[Djing]", `controller_filter${side + 1}`, (v) => { if (v > 0) { AirPlus.switchFilter(side); } });
        }
        engine.makeConnection("[Djing]", "controller_air", (v) => { if (v > 0) { AirPlus.setAir(!AirPlus.air); } });
    }
    engine.makeConnection("[Recording]", "status", (v) => AirPlus.light(0x41, v > 0));
    for (const cc of [0x04, 0x0A, 0x08, 0x0E]) { AirPlus.catchUp(cc); } // pitch e gain
    midi.sendShortMsg(0xB0, 0x7F, 0x7F); // chiede la posizione di fader e manopole
};
AirPlus.shutdown = function() {
    if (AirPlus.air) { AirPlus.setAir(false); }
    AirPlus.allOff();
};

// ------------------------------------------------------------------------- LED
AirPlus.connectSide = function(side) {
    AirPlus.connections[side].forEach((c) => c.disconnect());
    AirPlus.connections[side] = [];
    const g = AirPlus.group[side];
    const watch = function(group, key, callback) {
        const c = engine.makeConnection(group, key, callback);
        if (c) {
            AirPlus.connections[side].push(c);
            c.trigger();
        }
    };
    const follow = (group, key, note) => watch(group, key, (v) => AirPlus.light(note, v > 0));
    const L = AirPlus.led;

    follow(g, "play_indicator", L.play[side]);
    follow(g, "cue_indicator", L.cue[side]);
    follow(g, "bpm_matched", L.sync[side]);
    follow(g, "pfl", L.listen[side]);
    watch(g, "stem_eq", () => { for (const cc of side ? [0x0B, 0x0C, 0x0D] : [0x05, 0x06, 0x07]) { AirPlus.catchUp(cc); } });
    for (let i = 0; i < 4; i++) {
        follow(g, `hotcue_${i + 1}_status`, L.hotcue[side] + i);
        if (AirPlus.samplePads === "sampler") {
            follow(`[Sampler${side * 4 + i + 1}]`, "play_indicator", L.sample[side] + i);
        } else {
            follow(g, `hotcue_${i + 5}_status`, L.sample[side] + i);
        }
        follow(g, `beatloop_${AirPlus.loopSizes[i]}_enabled`, L.fx[side] + 4 + i);
    }
    // ogni deck ha il suo effetto: tasto 1 lo accende, 2 e 3 lo scelgono, 4 e' lo slip
    follow(AirPlus.unit(AirPlus.deckNumber(side)), `group_${g}_enable`, L.fx[side]);
    follow(g, "slip_enabled", L.fx[side] + 3);
    AirPlus.light(L.filter[side], AirPlus.knobFilter[side]);

    const beatLed = (step, on) => AirPlus.light(L.beat[side] + step, on);
    watch(g, "beat_active", function(v) {
        if (v <= 0 || engine.getValue(g, "play") === 0) { return; }
        beatLed(AirPlus.beat[side], false);
        AirPlus.beat[side] = (AirPlus.beat[side] + 1) % 4;
        beatLed(AirPlus.beat[side], true);
    });
    watch(g, "play", function(v) {
        if (v === 0) {
            for (let i = 0; i < 4; i++) { beatLed(i, false); }
            AirPlus.beat[side] = 3; // il prossimo battito accende il primo LED
        }
    });
};
AirPlus.updateHeadLeds = function() {
    const cueOnly = engine.getValue("[Master]", "headMix") < -0.5;
    AirPlus.light(0x37, cueOnly);
    AirPlus.light(0x38, !cueOnly);
};

// ------------------------------------------------------------ FADER E MANOPOLE
AirPlus.apply = function(cc, parameter) {
    const [group, key] = AirPlus.target(cc);
    engine.setParameter(group, key, parameter);
};
AirPlus.knob = function(_channel, cc, value) {
    AirPlus.msb[cc] = value;
    if (!AirPlus.hasLsb[cc]) { AirPlus.apply(cc, value / 0x7F); }
};
AirPlus.knobFine = function(_channel, control, value) { // seconda meta' dei 14 bit
    const cc = control - 0x20;
    if (AirPlus.msb[cc] === undefined) { return; }
    AirPlus.hasLsb[cc] = true;
    AirPlus.apply(cc, (AirPlus.msb[cc] * 128 + value) / 16383);
};

// ------------------------------------------------------------------------- JOG
// Il tasto Vinyl e l'interruttore nelle Impostazioni di Djing sono la stessa cosa.
AirPlus.setVinyl = function(on) {
    AirPlus.vinyl = on;
    AirPlus.light(0x39, on);
};
AirPlus.linkVinyl = function() {
    const c = engine.makeConnection("[Djing]", "vinyl", (v) => AirPlus.setVinyl(v > 0));
    AirPlus.vinylLinked = Boolean(c);
    if (c) {
        c.trigger();
    } else {
        AirPlus.setVinyl(AirPlus.vinyl);
    }
};
AirPlus.toggleVinyl = function() {
    const on = !AirPlus.vinyl;
    AirPlus.setVinyl(on);
    if (AirPlus.vinylLinked) { engine.setValue("[Djing]", "vinyl", on ? 1 : 0); }
};
AirPlus.jogTouch = function(side, value) {
    const deck = AirPlus.deckNumber(side);
    AirPlus.coasting[side] = 0;
    if (value > 0 && AirPlus.vinyl && !AirPlus.shift[side]) {
        const alpha = 1 / 8;
        engine.scratchEnable(deck, AirPlus.jogSteps, AirPlus.rpm, alpha, alpha / 32);
    } else if (engine.isScratching(deck)) {
        // con lo slip il brano riprende subito, e il piatto che gira ancora non lo sposta
        const slip = engine.getValue(AirPlus.group[side], "slip_enabled") > 0;
        engine.scratchDisable(deck, !slip);
        if (slip) { AirPlus.coasting[side] = Date.now(); }
    }
};
AirPlus.jogTurn = function(_channel, control, value) {
    const side = (control === 0x66 || control === 0x68) ? 0 : 1;
    const g = AirPlus.group[side];
    const deck = AirPlus.deckNumber(side);
    const delta = AirPlus.relative(value);
    if (engine.isScratching(deck)) {
        engine.scratchTick(deck, delta);
    } else if (AirPlus.shift[side]) {
        const pos = engine.getValue(g, "playposition") + delta * AirPlus.seekScale;
        engine.setValue(g, "playposition", Math.max(0, Math.min(1, pos)));
    } else if (AirPlus.coasting[side] > 0 && Date.now() - AirPlus.coasting[side] < 150) {
        AirPlus.coasting[side] = Date.now();
    } else {
        AirPlus.coasting[side] = 0;
        engine.setValue(g, "jog", delta * AirPlus.bendScale);
    }
};

// ---------------------------------------------------------------- TASTI DECK
// Ogni funzione riceve: lato (0 = A, 1 = B), valore (> 0 = premuto)
AirPlus.play = function(side, value) {
    const g = AirPlus.group[side];
    if (AirPlus.shift[side]) {
        engine.setValue(g, "play_stutter", value > 0 ? 1 : 0);
    } else if (value > 0) {
        AirPlus.toggle(g, "play");
    }
};
AirPlus.cue = function(side, value) {
    const g = AirPlus.group[side];
    if (AirPlus.shift[side] && value > 0) {
        engine.setValue(g, "start_stop", 1);
        engine.setValue(g, "start_stop", 0);
    } else {
        engine.setValue(g, "cue_default", value > 0 ? 1 : 0);
    }
};
AirPlus.sync = function(side, value) {
    if (value === 0) { return; }
    // copia una volta i BPM dell'altro deck; con SHIFT mette a tempo anche le battute
    const key = AirPlus.shift[side] ? "beatsync_phase" : "beatsync_tempo";
    engine.setValue(AirPlus.group[side], key, 1);
    engine.setValue(AirPlus.group[side], key, 0);
};
AirPlus.shiftKey = function(side, value) {
    AirPlus.shift[side] = value > 0;
};
AirPlus.filterKey = function(side, value) {
    if (value === 0) { return; }
    if (AirPlus.shift[side]) {
        AirPlus.toggle(AirPlus.group[side], "keylock");
        return;
    }
    AirPlus.switchFilter(side);
};
AirPlus.switchFilter = function(side) { // la manopola Gain diventa Filtro e viceversa
    AirPlus.knobFilter[side] = !AirPlus.knobFilter[side];
    if (AirPlus.vinylLinked) { engine.setValue("[Djing]", `controller_filter_on${side + 1}`, AirPlus.knobFilter[side] ? 1 : 0); }
    AirPlus.light(AirPlus.led.filter[side], AirPlus.knobFilter[side]);
    AirPlus.catchUp(AirPlus.gainCc[side]);
};
AirPlus.listen = function(side, value) {
    if (value === 0) { return; }
    if (AirPlus.shift[side]) {
        AirPlus.switchDeck(side);
    } else {
        AirPlus.toggle(AirPlus.group[side], "pfl");
    }
};
AirPlus.switchDeck = function(side) { // A <-> C, B <-> D
    if (engine.getValue("[App]", "num_decks") < 4) { return; }
    const old = AirPlus.deckNumber(side);
    if (engine.isScratching(old)) { engine.scratchDisable(old); }
    AirPlus.group[side] = `[Channel${old > 2 ? old - 2 : old + 2}]`;
    if (AirPlus.vinylLinked) { engine.setValue("[Djing]", `controller_deck${side + 1}`, AirPlus.deckNumber(side)); }
    AirPlus.connectSide(side);
    for (const cc in AirPlus.knobs) {
        if (AirPlus.knobs[cc][0] === side) { AirPlus.catchUp(Number(cc)); }
    }
};
AirPlus.load = function(side, value) {
    if (value > 0) { engine.setValue(AirPlus.group[side], "LoadSelectedTrack", 1); }
};

// ------------------------------------------------- 8 TASTI FX (BANCO 1 E 2)
AirPlus.fx = function(side, index, value) {
    const g = AirPlus.group[side];
    if (index >= 4) { // banco 2: loop
        if (value > 0) { engine.setValue(g, `beatloop_${AirPlus.loopSizes[index - 4]}_toggle`, 1); }
    } else if (value === 0) {
        return;
    } else if (index === 3) {
        AirPlus.toggle(g, "slip_enabled");
    } else if (index === 0) {
        AirPlus.toggle(AirPlus.unit(AirPlus.deckNumber(side)), `group_${g}_enable`);
    } else {
        engine.setValue(AirPlus.slot(AirPlus.deckNumber(side)), index === 1 ? "prev_effect" : "next_effect", 1);
    }
};
AirPlus.fxShift = function(side, index, value) {
    const g = AirPlus.group[side];
    const on = value > 0 ? 1 : 0;
    if (index < 3) {
        if (!on) { return; }
        if (index === 2) {
            AirPlus.toggle("[Djing]", `fx_params${AirPlus.deckNumber(side)}`);
        } else {
            AirPlus.chooseAir(index ? "effect" : "filter", side);
        }
        return;
    }
    engine.setValue(g, ["reverseroll", "loop_halve", "loop_double",
        "beatjump_4_backward", "beatjump_4_forward"][index - 3], on);
};

// ------------------------------------------------------------------------- PAD
AirPlus.pad = function(side, index, value) {
    const g = AirPlus.group[side];
    const on = value > 0 ? 1 : 0;
    if (index >= 4 && AirPlus.samplePads === "sampler") {
        const s = `[Sampler${side * 4 + index - 3}]`;
        if (!on) { return; }
        if (AirPlus.shift[side]) {
            engine.setValue(s, "LoadSelectedTrack", 1);
        } else {
            engine.setValue(s, "cue_gotoandplay", 1);
        }
        return;
    }
    const name = `hotcue_${index + 1}_`;
    if (!on) {
        engine.setValue(g, `${name}activate`, 0);
        engine.setValue(g, `${name}clear`, 0);
    } else {
        engine.setValue(g, name + (AirPlus.shift[side] ? "clear" : "activate"), 1);
    }
};

// ------------------------------------------------------------------ SENSORE AIR
// Magic lo accende e lo spegne. All'inizio muove il filtro dei due deck: mano lontana = suono
// pulito, mano vicina = via i bassi. Shift + FX 1 e 2 scelgono filtro o effetto di quel deck;
// con l'effetto, la mano vicina ne aumenta la quantita'. Spegnendolo torna tutto com'era.
AirPlus.airTarget = function(side) {
    const n = AirPlus.deckNumber(side);
    if (AirPlus.airMode === "filter") {
        return {group: `[QuickEffectRack1_[Channel${n}]]`, key: "super1", rest: 0.5};
    }
    return engine.getValue("[Djing]", `fx_full${n}`) > 0 ?
        {group: AirPlus.slot(n), key: "meta", rest: 0} :
        {group: AirPlus.unit(n), key: "mix", rest: 0};
};
AirPlus.setAir = function(on) {
    if (on) {
        AirPlus.airSaved = AirPlus.airSides.map((side) => {
            const t = AirPlus.airTarget(side);
            t.value = engine.getValue(t.group, t.key);
            engine.setValue(t.group, t.key, t.rest);
            return t;
        });
    } else {
        AirPlus.airSaved.forEach((t) => engine.setValue(t.group, t.key, t.value));
        AirPlus.airSaved = [];
    }
    AirPlus.air = on;
    if (AirPlus.vinylLinked) { engine.setValue("[Djing]", "controller_air_on", on ? 1 : 0); }
    AirPlus.light(0x42, on);
};
AirPlus.chooseAir = function(mode, side) {
    const wasOn = AirPlus.air;
    if (wasOn) { AirPlus.setAir(false); }
    AirPlus.airMode = mode;
    AirPlus.airSides = [side];
    if (wasOn) { AirPlus.setAir(true); }
};
AirPlus.airMove = function(_channel, _control, value) {
    if (!AirPlus.air) { return; }
    AirPlus.airSaved.forEach((t) => engine.setValue(t.group, t.key, t.rest + (1 - t.rest) * value / 0x7F));
};

// ------------------------------------------------------------- TASTI GENERALI
AirPlus.common = function(note, value) {
    if (value === 0) { return; }
    const shift = AirPlus.shift[0] || AirPlus.shift[1];
    switch (note) {
    case 0x37: engine.setValue("[Master]", "headMix", -1); AirPlus.updateHeadLeds(); break;
    case 0x38: engine.setValue("[Master]", "headMix", 0); AirPlus.updateHeadLeds(); break;
    case 0x39: AirPlus.toggleVinyl(); break;
    case 0x41: engine.setValue("[Recording]", "toggle_recording", 1); break;
    case 0x42: AirPlus.setAir(!AirPlus.air); break;
    case 0x43: engine.setValue("[Library]", shift ? "MoveFocusForward" : "GoToItem", 1); break;
    }
};
AirPlus.browse = function(_channel, _control, value) {
    engine.setValue("[Library]", "MoveVertical", AirPlus.relative(value));
};

// ------------------------------------------------------- SMISTAMENTO DELLE NOTE
AirPlus.deckKeys = ["play", "cue", "sync", "shiftKey", null, null, "filterKey", null, "listen", "load", "jogTouch"];
AirPlus.note = function(_channel, note, value, status) {
    if ((status & 0xF0) === 0x80) { value = 0; }
    if (note >= 0x44) {
        const n = note - 0x44;
        AirPlus.pad(n >> 3, n & 7, value);
    } else if (note >= 0x37) {
        AirPlus.common(note, value);
    } else {
        const side = note >= 0x1C ? 1 : 0;
        const n = note - (side ? 0x1C : 0x01);
        if (n < 8) {
            AirPlus.fx(side, n, value);
        } else if (n < 16) {
            AirPlus.fxShift(side, n - 8, value);
        } else if (AirPlus.deckKeys[n - 16]) {
            AirPlus[AirPlus.deckKeys[n - 16]](side, value);
        }
    }
};
