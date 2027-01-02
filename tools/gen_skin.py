#!/usr/bin/env python3
"""Genera skin/Djing (skin.xml, style.qss e immagini) per Mixxx 2.4 o successivo."""
import struct
import zlib
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "skin" / "Djing"
IMG = OUT / "img"
COL = {1: "#ff9f5a", 2: "#3d8bfd", 3: "#45d6b5", 4: "#a98bff"}
LET = {1: "A", 2: "B", 3: "C", 4: "D"}
BG, PANEL, WELL, KEY, LINE = "#090a0c", "#14161a", "#050607", "#22252b", "#3a3e47"
INK, SOFT = "#eef0f3", "#a3a9b4"
BLUE, AMBER, LIME, PINK, RED = "#3d8bfd", "#ffab2e", "#a6e34b", "#ee7fc0", "#ff4b3a"
FXCOL = COL  # un effetto per deck, dello stesso colore
PADS = ["#ee7fc0", "#ff9f5a", "#ffd75e", "#7ddc7a", "#45d6b5", "#5aa7ff", "#8f86ff", "#d77cff"]


def esc(t):
    return t.replace("&", "&amp;").replace("<", "&lt;")


def conn(key, extra=""):
    return f"<Connection><ConfigKey>{key}</ConfigKey>{extra}</Connection>"


def visible(key, invert=False):
    return conn(key, ("<Transform><Not/></Transform>" if invert else "") + "<BindProperty>visible</BindProperty>")


def when(key, value):
    """Visibile solo quando il comando vale esattamente value."""
    return conn(key, f"<Transform><IsEqual>{value}</IsEqual></Transform><BindProperty>visible</BindProperty>")


def box(children, layout="horizontal", name="", size="", extra="", attr=""):
    return (f"<WidgetGroup{attr}>" + (f"<ObjectName>{name}</ObjectName>" if name else "")
            + (f"<Size>{size}</Size>" if size else "<SizePolicy>me,min</SizePolicy>")
            + f"<Layout>{layout}</Layout><Children>{''.join(children)}</Children>{extra}</WidgetGroup>")


def spacer(size="1me,1min"):
    return box([], size=size)


def label(text, name="Soft", size="", align=""):
    align = align or ("left" if name.startswith(("Set", "Title")) else "center")
    return f"<Label><ObjectName>{name}</ObjectName>" + (f"<Size>{size}</Size>" if size else "") + \
        f"<Text>{esc(text)}</Text><Alignment>{align}</Alignment></Label>"


def button(text, key, name="Key", size="40min,34f", toggle=True, tip="", display="", icons=None, extra="", hint=""):
    n = len(text) if isinstance(text, list) else 2 if toggle else 1
    states = ""
    for i in range(n):
        icon = f"<Unpressed scalemode=\"STRETCH_ASPECT\">img/{icons[i]}</Unpressed><Pressed scalemode=\"STRETCH_ASPECT\">img/{icons[i]}</Pressed>" if icons else ""
        states += f"<State><Number>{i}</Number><Text>{esc(text if isinstance(text, str) else text[i])}</Text>{icon}</State>"
    c = conn(key, "<EmitOnPressAndRelease>true</EmitOnPressAndRelease><ButtonState>LeftButton</ButtonState>"
             + ("<ConnectValueToWidget>false</ConnectValueToWidget>" if display else ""))
    if display:
        c += conn(display, "<ConnectValueFromWidget>false</ConnectValueFromWidget>")
    return (f"<PushButton><ObjectName>{name}</ObjectName>" + (f"<TooltipId>{tip}</TooltipId>" if tip else "") + (f"<Tooltip>{esc(hint)}</Tooltip>" if hint else "")
            + f"<Size>{size}</Size><NumberStates>{n}</NumberStates>{states}{c}{extra}</PushButton>")


def choice(text, key, high, size):
    """Tasto che porta un comando continuo al massimo (high) o al minimo e resta acceso in quella posizione."""
    flip = "" if high else "<Transform><Invert/></Transform>"
    states = "".join(f"<State><Number>{i}</Number><Text>{text}</Text></State>" for i in (0, 1))
    return (f"<PushButton><ObjectName>Amber</ObjectName><Size>{size}</Size><NumberStates>2</NumberStates>{states}"
            + conn(key, "<EmitOnPressAndRelease>false</EmitOnPressAndRelease><EmitOnDownPress>true</EmitOnDownPress><ButtonState>LeftButton</ButtonState>" + flip
                   + ("" if high else "<ConnectValueToWidget>false</ConnectValueToWidget>"))
            + ("" if high else conn(key, "<Transform><Not/></Transform><ConnectValueFromWidget>false</ConnectValueFromWidget>"))
            + "</PushButton>")


def knob(key, text, color, tip="", bipolar=True, size=44):
    return box([
        f"<KnobComposed><TooltipId>{tip}</TooltipId><Size>{size}f,{size}f</Size><Knob>img/knob.svg</Knob>"
        f"<BackPath>img/knob_bg.svg</BackPath><MinAngle>-135</MinAngle><MaxAngle>135</MaxAngle>"
        f"<ArcRadius>{size * 0.41:.0f}</ArcRadius><ArcThickness>4</ArcThickness><ArcBgThickness>4</ArcBgThickness>"
        f"<ArcColor>{color}</ArcColor><ArcBgColor>{LINE}</ArcBgColor><ArcRoundCaps>true</ArcRoundCaps>"
        f"<ArcUnipolar>{'false' if bipolar else 'true'}</ArcUnipolar>{conn(key)}</KnobComposed>",
        *([label(text)] if text else [])], "vertical", "Center", "48min,min" if text else f"{size}f,{size}f")


def side_knob(key, text, color, tip, left=True, bipolar=True, kill=""):
    row = [button(text, kill, "Kill", "40me,20f", tip=tip + "Kill") if kill else label(text, "Tiny", "40me,34f"), knob(key, "", color, tip, bipolar, 34)]
    return box(row if left else row[::-1], name="Center", size="76me,34f")


def slider(key, color, horizontal, size, tip="", handle="", axis=None):
    o = "h" if horizontal else "v"
    return (f"<SliderComposed><TooltipId>{tip}</TooltipId><Size>{size}</Size>"
            f"<Slider scalemode=\"STRETCH\">img/groove_{o}.svg</Slider>"
            f"<Handle scalemode=\"STRETCH_ASPECT\">img/handle_{o}.svg</Handle>"
            f"<Horizontal>{'true' if horizontal else 'false'}</Horizontal>"
            + f"{conn(key, '<EmitOnDownPress>false</EmitOnDownPress>')}</SliderComposed>")


def marks(c, big):
    loop = (f"<MarkRange><StartControl>loop_start_position</StartControl><EndControl>loop_end_position</EndControl>"
            f"<EnabledControl>loop_enabled</EnabledControl><Color>#ffffff</Color><Opacity>0.28</Opacity>"
            f"<DisabledColor>#ffffff</DisabledColor><DisabledOpacity>0.1</DisabledOpacity></MarkRange>")
    al = "top" if big else "bottom|right"
    return (f"<DefaultMark><Align>{al}</Align><Color>{c}</Color><TextColor>#0b0c0e</TextColor><Text> %1 </Text></DefaultMark>"
            f"<Mark><Control>cue_point</Control><Text>Cue</Text><Align>bottom|right</Align><Color>#ffffff</Color>"
            f"<TextColor>#0b0c0e</TextColor></Mark>{loop}")


def signal(c):
    low, mid, high = "#ff4326", "#3f8fe0", "#ffe9c2"
    return "".join(f"<Signal{k}LowColor>{low}</Signal{k}LowColor><Signal{k}MidColor>{mid}</Signal{k}MidColor>"
                   f"<Signal{k}HighColor>{high}</Signal{k}HighColor>" for k in ("", "RGB")) \
        + f"<SignalColor>{low}</SignalColor><AxesColor>{WELL}</AxesColor>"


GRID = {"QUI": "Una battuta cade qui", "UNO": "Il primo quarto della misura è qui: da qui si contano battute e frasi", "‹": "Sposta la griglia indietro", "›": "Sposta la griglia avanti", "½": "Sposta la griglia di mezza battuta",
        "COPIA": "Allinea la griglia a quella dell'altro deck", "TAP": "Batti il tempo per dare i BPM", "TORNA": "Annulla l'ultima modifica alla griglia"}


def deck(n):
    g, c, L = f"[Channel{n}]", COL[n], LET[n]
    two = lambda ch, view="[Djing],pads", **k: box([box(ch, extra=visible(view), **k)], extra=visible("[Skin],show_4decks", True)) if n < 3 else ""
    prop = lambda name, what, tip: (
        f"<TrackProperty><ObjectName>{name}</ObjectName><TooltipId>{tip}</TooltipId><SizePolicy>me,min</SizePolicy>"
        f"<MinimumSize>1,</MinimumSize><Property>{what}</Property><Group>{g}</Group><Elide>right</Elide></TrackProperty>")
    head = box([
        f"<CoverArt><TooltipId>coverart</TooltipId><Size>42f,42f</Size><DefaultCover>skin:img/cover.svg</DefaultCover><Group>{g}</Group>{visible('[Djing],covers')}</CoverArt>",
        box([prop("Title", "titleInfo", "track_title"), prop("Soft", "artist", "track_artist"), f"<Label><ObjectName>Empty</ObjectName><SizePolicy>me,min</SizePolicy><Text>Trascina qui un brano</Text>{visible(g + ',track_loaded', True)}</Label>"], "vertical", "Tight", "1me,42f", visible("[Djing],titles")), spacer("1me,1f"),
        f"<Key><ObjectName>KeyTag</ObjectName><TooltipId>visual_key</TooltipId><Size>40min,20f</Size><Group>{g}</Group>"
        f"<DisplayCents>false</DisplayCents><Alignment>center</Alignment>{conn(g + ',visual_key')}{visible(g + ',track_loaded')}</Key>",
        f"<NumberPos><ObjectName>Left</ObjectName><TooltipId>track_time</TooltipId><Size>82min,42f</Size><Group>{g}</Group>"
        f"<Alignment>right</Alignment>{conn(g + ',end_of_track', '<BindProperty>highlight</BindProperty>')}{visible(g + ',track_loaded')}</NumberPos>",
        box([f"<NumberBpm><ObjectName>Big</ObjectName><TooltipId>visual_bpm</TooltipId><Size>74f,24f</Size><Group>{g}</Group>"
             f"<NumberOfDigits>2</NumberOfDigits><Alignment>right</Alignment>{conn(g + ',visual_bpm')}</NumberBpm>",
             box([f"<StatusLight><Size>12f,12f</Size><PathStatusLight>img/beat1.svg</PathStatusLight><PathBack>img/beat0.svg</PathBack>{conn(g + ',beat_active')}</StatusLight>",
             f"<NumberRate><ObjectName>SoftRight</ObjectName><TooltipId>rate_display</TooltipId><Size>56f,18f</Size><Group>{g}</Group>"
             f"<NumberOfDigits>1</NumberOfDigits><Alignment>right</Alignment></NumberRate>"], name="Row", size="74f,18f")],
            "vertical", "Tight", "74f,42f"),
        label(L, f"Letter{L}", "32f,42f"),
    ], name="Row", size="1me,42f")
    syncs = box([
        button("‹", f"{g},nudge_back", "Key", "24f,23f", False, hint="Sposta un poco indietro. Se il brano suona, tieni premuto: rallenta finché lasci"),
        button("›", f"{g},nudge_forward", "Key", "24f,23f", False, hint="Sposta un poco avanti. Se il brano suona, tieni premuto: accelera finché lasci"),
        # la barretta della fase prende tutto lo spazio libero: si legge meglio
        box([box([f"<SliderComposed><Size>1me,23f</Size><Slider scalemode=\"STRETCH\">img/phase.svg</Slider>"
             f"<Handle scalemode=\"STRETCH_ASPECT\">img/phase_mark.svg</Handle><Horizontal>true</Horizontal>"
             f"{conn(g + ',beat_offset', '<ConnectValueFromWidget>false</ConnectValueFromWidget>')}</SliderComposed>"], name="Row", size="1me,23f",
            extra=visible(f"{g},beat_offset_state"))], name="Row", size="40me,23f"),
        button("ALLINEA", f"{g},beatsync_phase", "Key", "64f,23f", False, hint="Mette a tempo le battute con l'altro deck"),
        box([button("ADATTI", f"{g},find_matching", "Key", "58f,23f", False, hint="Cerca i brani con tonalità e BPM compatibili")],
            name="Row", size="0min,23f", extra=visible("[Djing],more_keys")),
        *([box([box([button("CATTURA", f"{g},capture", "Key", "66f,23f", False, hint="Mette il loop, o le ultime battute, nel primo campione vuoto")], size="66f,23f", extra=visible("[Skin],show_4decks", True))], size="0min,23f", extra=visible("[Djing],show_samples"))] if n < 3 else []),
        *([box([box([box([box([f"<DjingNextPart><Group>{g}</Group><Size>76f,23f</Size></DjingNextPart>"], size="76f,23f", extra=visible(f"{g},parts_ready"))],
                         name="Row", size="76f,23f")], name="Row", size="0min,23f", extra=visible("[Djing],parts"))],
               name="Row", size="0min,23f", extra=visible("[Skin],show_4decks", True))] if n < 3 else []),
        label("SALTA", "Tiny", "38f,23f"), button("‹", f"{g},beatjump_backward", "Key", "28f,23f", False, "beatjump_backward"),
        f"<BeatSpinBox><TooltipId>beatjump_size</TooltipId><ObjectName>Spin</ObjectName><Size>40f,23f</Size><Value>{g},beatjump_size</Value></BeatSpinBox>",
        button("›", f"{g},beatjump_forward", "Key", "28f,23f", False, "beatjump_forward"),
    ], name="Row", size="1me,23f", extra=visible("[Djing],sync_row"))
    spin = box([f"<Spinny><TooltipId>spinny</TooltipId><Size>110f,110f</Size><Group>{g}</Group>"
                "<PathBackground scalemode=\"STRETCH\">img/platter.svg</PathBackground><PathForeground scalemode=\"STRETCH\">img/needle.svg</PathForeground>"
                "<PathGhost scalemode=\"STRETCH\">img/ghost.svg</PathGhost><PathMask scalemode=\"STRETCH\">img/mask.svg</PathMask><ShowCover>true</ShowCover></Spinny>"],
               "vertical", "Center", "110f,110f", visible("[Djing],platters")) if n < 3 else ""
    wave = box([
        *([spin] if spin else []),
        f"<Visual><TooltipId>waveform_display</TooltipId><Group>{g}</Group><Size>1me,34me</Size><BgColor>{WELL}</BgColor>{signal(c)}"
        f"<BeatColor>#ffffff</BeatColor><PlayPosColor>#ffffff</PlayPosColor><EndOfTrackColor>#ff5a5a</EndOfTrackColor>"
        f"{marks(c, True)}</Visual>",
        box([button([f"±{r}" for r in (8, 16, 24, 32, 50, 100)], f"{g},rate_range_step", "Small", "42f,17f", hint="Escursione della velocità"),
             slider(f"{g},rate", c, False, "36f,34me", "rate", LET[n], "0.5"),
             box([box([button("−", f"{g},rate_perm_down_small", "Small", "20f,17f", False, hint="Rallenta di pochissimo"),
                       button("+", f"{g},rate_perm_up_small", "Small", "20f,17f", False, hint="Accelera di pochissimo")], name="Tiles", size="42f,17f")],
                 size="42f,0min", extra=visible("[Skin],show_4decks", True)),
             button("0", f"{g},rate_set_zero", "Small", "42f,17f", False, hint="Velocità originale")], "vertical", "Center", "42f,34me"),
    ], name="Row", size="1me,34me")
    over = two([f"<Overview><TooltipId>waveform_overview</TooltipId><Group>{g}</Group><Size>1me,23f</Size><BgColor>{WELL}</BgColor>"
                f"<PlayedOverlayColor>#99050607</PlayedOverlayColor>{signal(c)}<PlayPosColor>#ffffff</PlayPosColor>{marks(c, False)}"
                f"{conn(g + ',playposition', '<EmitOnDownPress>false</EmitOnDownPress>')}</Overview>",
                button("KEY", f"{g},keylock", "Pink", "42f,23f", tip="keylock")], name="Row", size="1me,23f", view="[Djing],overview")
    # le parti del brano, sotto l'onda intera e larghe uguale
    parts = two([box([f"<DjingParts><Group>{g}</Group><Size>1me,14f</Size></DjingParts>", spacer("42f,14f")], name="Row", size="1me,14f",
                     extra=visible("[Djing],parts"))], size="1me,14f", view="[Djing],overview")
    def transport(small, extra=""):
        # con 4 deck lo spazio è poco: tasti più stretti
        play, key, slip, arrow, loop, spin, out = (48, 42, 38, 24, 46, 40, 38) if small else (58, 52, 46, 28, 52, 44, 44)
        return box([
        box([button("", f"{g},play", "Play", f"{play}f,29f", hint="Play e pausa. Tasto destro: parte sulla prossima frase dell'altro deck",
                    display=f"{g},play_indicator", icons=["play.svg", "pause.svg"],
                    extra=conn(f"{g},phrase_toggle", "<EmitOnPressAndRelease>true</EmitOnPressAndRelease><ButtonState>RightButton</ButtonState>"))], size=f"{play}f,29f", extra=visible(f"{g},play_on_phrase", True)),
        box([button("ATTESA", f"{g},phrase_toggle", "Amber1", f"{play}f,29f", False, hint="Parte da solo sulla prossima frase. Tocca per annullare")], size=f"{play}f,29f", extra=visible(f"{g},play_on_phrase")),
        button("CUE", f"{g},cue_default", "Amber", f"{key}f,29f", tip="cue_default_cue_gotoandstop", display=f"{g},cue_indicator"),
        button("SYNC", f"{g},beatsync_tempo", "Blue", f"{key}f,29f", display=f"{g},bpm_matched", hint="Copia i BPM dell'altro deck, una volta"),
        button("SNAP", f"{g},quantize", "Amber", f"{key}f,29f", tip="quantize"),
        button("SLIP", f"{g},slip_enabled", "Blue", f"{slip}f,29f", tip="slip_mode"),
        spacer(),
        button("‹", f"{g},loop_halve", "Key", f"{arrow}f,29f", False, "loop_halve"),
        button("LOOP", f"{g},beatloop_activate", "Lime", f"{loop}f,29f", tip="beatloop_activate", display=f"{g},loop_enabled"),
        f"<BeatSpinBox><TooltipId>beatloop_size</TooltipId><ObjectName>Spin</ObjectName><Size>{spin}f,29f</Size><Value>{g},beatloop_size</Value></BeatSpinBox>",
        button("›", f"{g},loop_double", "Key", f"{arrow}f,29f", False, "loop_double"),
        button("ESCI", f"{g},reloop_toggle", "Key", f"{out}f,29f", False, "reloop_toggle"),
    ], name="Row", size="1me,29f", extra=extra)
    trans = transport(False, visible("[Skin],show_4decks", True)) + transport(True, visible("[Skin],show_4decks")) if n < 3 else transport(True)
    tabs = [("CUE", "cue"), ("LOOP", "loop"), ("ROLL", "roll"), ("SLICER", "slice"), ("STEM", "stem"), ("STEM FX", "stemfx"),
            ("NOTE", "note"), ("SALTA", "jump"), ("EXTRA", "extra"), ("GRIGLIA", "grid")]
    tab_row = two([*[button(t, f"[Djing],pad_{k}{n}", "Tab", "40me,22f",
                         extra=visible("[Djing],more_pads") if k in ("note", "jump", "extra", "grid") else "") for t, k in tabs]], name="Seg", size="1me,22f")

    def pads(kind):
        if kind == "cue":
            return [f"<HotcueButton><TooltipId>hotcue</TooltipId><ObjectName>Hotcue</ObjectName><Size>30me,36f</Size><Group>{g}</Group>"
                    f"<Hotcue>{i}</Hotcue><Hover>true</Hover><NumberStates>3</NumberStates>"
                    + "".join(f"<State><Number>{s}</Number><Text>{i}</Text></State>" for s in range(3)) + "</HotcueButton>" for i in range(1, 9)]
        if kind == "loop":
            return [button("IN", f"{g},loop_in", "Lime1", "34f,36f", False, hint="Inizio del loop, a mano. Tenuto premuto con il loop acceso: lo sposti"),
                    button("OUT", f"{g},loop_out", "Lime1", "34f,36f", False, hint="Fine del loop, a mano. Tenuto premuto con il loop acceso: la sposti")] + \
                   [button(t, f"{g},beatloop_{v}_toggle", f"Pad{i}", "30me,36f", display=f"{g},beatloop_{v}_enabled")
                    for i, (t, v) in enumerate([("1/4", "0.25"), ("1/2", "0.5"), ("1", "1"), ("2", "2"), ("4", "4"), ("8", "8"), ("16", "16"), ("32", "32")])]
        if kind == "roll":
            return [button(t, f"{g},beatlooproll_{v}_activate", f"Pad{i}", "30me,36f", False)
                    for i, (t, v) in enumerate([("1/16", "0.0625"), ("1/8", "0.125"), ("1/4", "0.25"), ("1/2", "0.5"), ("1", "1"), ("2", "2"), ("4", "4"), ("8", "8")])]
        if kind == "jump":
            return [button(t, f"{g},beatjump_{v}", f"Pad{i}", "30me,36f", False)
                    for i, (t, v) in enumerate([("−32", "32_backward"), ("−16", "16_backward"), ("−4", "4_backward"), ("−1", "1_backward"),
                                 ("+1", "1_forward"), ("+4", "4_forward"), ("+16", "16_forward"), ("+32", "32_forward")])]
        if kind == "extra":
            return [button(t, f"{g},{k}", f"Mini{i % 8}", "30me,36f", tog) for i, (t, k, tog) in enumerate([
                ("CENSURA", "reverseroll", False), ("REVERSE", "reverse", True), ("GIRO", "spinback", False), ("FRENO", "brake", False),
                ("TONO −", "pitch_down", False), ("TONO +", "pitch_up", False), ("ACCORDA", "sync_key", False), ("TONO 0", "reset_key", False),
                ("RIPETI", "repeat", True), ("ESPELLI", "eject", False)])]
        if kind == "slice":  # tieni premuto: ripete quella battuta; il pad acceso segue il brano
            return [f"<PushButton><ObjectName>Pad{i}</ObjectName><Tooltip>Tieni premuto per ripetere la battuta {i + 1} di 8</Tooltip><Size>30me,36f</Size><NumberStates>2</NumberStates>"
                    + "".join(f"<State><Number>{q}</Number><Text>{i + 1}</Text></State>" for q in (0, 1))
                    + conn(f"{g},slice_{i + 1}", "<EmitOnPressAndRelease>true</EmitOnPressAndRelease><ButtonState>LeftButton</ButtonState><ConnectValueToWidget>false</ConnectValueToWidget>")
                    + conn(f"{g},slice_now", f"<Transform><IsEqual>{i + 1}</IsEqual></Transform><ConnectValueFromWidget>false</ConnectValueFromWidget>") + "</PushButton>" for i in range(8)]
        if kind == "note":
            return [button(t, f"{g},note_{i + 1}", f"Pad{i}", "30me,36f", False, hint="Suona il cue 1 in questa tonalità, in semitoni")
                    for i, t in enumerate(["−5", "−3", "−2", "0", "+2", "+3", "+5", "+7"])]
        if kind == "stemfx":
            names = ((4, "VOCE"), (3, "STRUM."), (2, "BASSO"), (1, "BATT."))
            return [box([button(f"FX\n{t}", f"[EffectRack1_EffectUnit{n}],group_[Channel{n}_Stem{i}]_enable", f"FxS{n}", "30me,36f") for i, t in names],
                        name="Row", size="1me,36f", extra=when(f"{g},stems_state", 3)),
                    box([label("Effetto solo su voce, strumenti, basso o batteria. Prima calcola gli stem di questo brano.", "SetHint", "1me,36f")], size="1me,36f",
                        extra=conn(f"{g},stems_state", "<Transform><IsEqual>3</IsEqual><Not/></Transform><BindProperty>visible</BindProperty>"))]
        if kind == "grid":
            return [button(t, f"{g},{k}", f"Mini{i % 8}", "30me,36f", False, hint=GRID.get(t, "")) for i, (t, k) in enumerate([
                ("QUI", "beats_translate_curpos"), ("UNO", "bar_here"), ("‹", "beats_translate_earlier"), ("›", "beats_translate_later"), ("½", "beats_translate_half"), ("COPIA", "beats_translate_match_alignment"),
                ("BPM −", "beats_adjust_slower"), ("BPM +", "beats_adjust_faster"), ("÷2", "beats_set_halve"), ("×2", "beats_set_double"), ("TAP", "bpm_tap"), ("TORNA", "beats_undo_adjustment")])] + \
                [button("FISSA", f"{g},bpmlock", "Mini3", "30me,36f", hint="Blocca i BPM: nessuno li cambia più")]
        state = f"{g},stems_state"
        full = "1me,36f"
        return [
            box([button("CALCOLA STEM", f"{g},stems_make", "Blue1", "130f,36f", False),
                 label("Separa voce, batteria, basso e strumenti. Una volta sola per brano.", "SetHint", "1me,36f")],
                name="Row", size=full, extra=when(state, 0)),
            box([box([label("In coda", "SetName", "128f,18f")], size="128f,18f", extra=when(f"{g},stems_phase", 0)),
                 box([label("Scarico il modello", "SetName", "128f,18f")], size="128f,18f", extra=when(f"{g},stems_phase", 1)),
                 box([label("Calcolo gli stem", "SetName", "128f,18f")], size="128f,18f", extra=when(f"{g},stems_phase", 2)),
                 f"<Number><ObjectName>Big</ObjectName><Size>34f,24f</Size><NumberOfDigits>0</NumberOfDigits><Alignment>right</Alignment>{conn(g + ',stems_percent')}</Number>",
                 label("%", "Soft", "14f,24f"),
                 f"<VuMeter><Size>40me,8f</Size><PathBack scalemode=\"STRETCH\">img/bar_bg.svg</PathBack><PathVu scalemode=\"STRETCH\">img/bar.svg</PathVu>"
                 f"<Horizontal>true</Horizontal><PeakHoldSize>0</PeakHoldSize><PeakHoldTime>0</PeakHoldTime><PeakFallTime>0</PeakFallTime><PeakFallStep>0</PeakFallStep>{conn(g + ',stems_progress')}</VuMeter>",
                 button("ANNULLA", f"{g},stems_make", "Key", "72f,28f", False)], name="Row", size=full, extra=when(state, 1)),
            box([button("USA GLI STEM", f"{g},stems_make", "Blue1", "130f,36f", False),
                 label("Pronti. Il brano continua dal punto in cui è.", "SetHint", "1me,36f")], name="Row", size=full, extra=when(state, 2)),
            box([*[button(t, f"[Channel{n}_Stem{i}],mute", f"Stem{i}", "38me,36f")
                   for i, t in enumerate(["BATT.", "BASSO", "STRUM.", "VOCE"], 1)],
                 *[button(t, f"{g},stems_{k}", "Preset", f"{w}f,36f")
                   for t, k, w in (("SOLO\nVOCE", "only_vocals", 50), ("SENZA\nVOCE", "no_vocals", 50), ("SOLO\nBATT.", "only_drums", 50), ("TUTTO", "all", 50))],
                 box([button("HQ", f"{g},stems_better", "Key", "30f,36f", False)], size="30f,36f", extra=visible(f"{g},stems_quality"))],
                name="Row", size=full, extra=when(state, 3)),
            box([button("RIPROVA", f"{g},stems_make", "Amber1", "130f,36f", False),
                 label("Stem non riusciti. Il motivo è in Impostazioni, Stem.", "SetHint", "1me,36f")], name="Row", size=full, extra=when(state, 4)),
        ]
    stack = two(["<WidgetStack><Size>1me,36f</Size><Children>"
                 + "".join(box(pads(k), name="Row", size="1me,36f", attr=f' trigger="[Djing],pad_{k}{n}"') for _, k in tabs)
                 + "</Children></WidgetStack>"], size="1me,36f")
    other = n + 2
    drop = two([label(LET[other] if n < 3 else "", f"Tag{LET[other] if n < 3 else L}", "20f,18f"), label("vuoto, apri per usare 4 deck", "Soft", "190f,20f"),
                button(f"Apri {LET[other] if n < 3 else ''}", "[Skin],show_4decks", "Key", "64f,19f")], name="Drop", size="1me,26f", view="[Djing],drop")
    body = [head, syncs, wave, over, parts, trans, tab_row, stack, drop]
    inner = "".join(body)
    vis = visible("[Skin],show_4decks") if n > 2 else ""
    return (f"<TrackWidgetGroup><ObjectName>Deck</ObjectName><Group>{g}</Group><Size>430i,120me</Size><Layout>vertical</Layout>"
            f"<Children>{inner}</Children></TrackWidgetGroup>") if n < 3 else box([
        f"<TrackWidgetGroup><ObjectName>DeckIn</ObjectName><Group>{g}</Group><Size>420me,110me</Size><Layout>vertical</Layout>"
        f"<Children>{inner}</Children></TrackWidgetGroup>"], "vertical", "Deck", "430i,120me", vis)


def channel(n):
    g, c, L = f"[Channel{n}]", COL[n], LET[n]
    eq = f"[EqualizerRack1_{g}_Effect1]"
    left = n in (1, 3)
    row = lambda k, p, tip: box([
        box([side_knob(f"{eq},parameter{p}", k, c, tip, left, kill=f"{eq},button_parameter{p}")], size="76me,34f", extra=visible(f"{g},stem_eq", True)),
        box([side_knob(f"{g},stem_{ {3: 'vocal', 2: 'music', 1: 'beat'}[p]}", {3: "VOCE", 2: "STRUM.", 1: "RITMO"}[p], INK, "", left)], size="76me,34f", extra=visible(f"{g},stem_eq"))],
        size="76me,34f")
    stem_eq = box([button("STEM", f"{g},stem_eq", "SmallOn", "38f,18f", hint="Le 3 manopole dell'equalizzatore regolano voce, strumenti e ritmo")], size="38f,18f", extra=when(f"{g},stems_state", 3))
    vol = [slider(f"{g},volume", BLUE, False, "30f,40me", "channel_volume"), vu(f"{g},vu_meter", "10f,40me")]
    return box([
        box([spacer(), label(L, f"Tag{L}", "20f,18f"), stem_eq, spacer()], name="Row", size="80me,18f"),
        side_knob(f"{g},pregain", "GAIN", c, "pregain", left),
        row("ALTI", 3, "filterHigh"), row("MEDI", 2, "filterMid"), row("BASSI", 1, "filterLow"),
        box((lambda row: row if left else row[::-1])([
            button(["FILTRO", "ECO", "RIVERB.", "FLANG.", "CRUSH"], f"{g},filter_fx", "FilterFx", "40me,20f", hint="Effetto della manopola. Tocca per cambiarlo: filtro da solo, oppure con eco, riverbero, flanger o crush"),
            knob(f"[QuickEffectRack1_{g}],super1", "", c, "QuickEffectRack_super1", True, 34)]), name="Center", size="76me,34f"),
        button("", f"{g},pfl", "Phones", "80me,22f", tip="pfl", icons=["phones0.svg", "phones1.svg"]),
        box([button(["‹ A", "A · B", "B ›"], f"{g},orientation", "Side", "80me,18f", hint="Lato del crossfader: A, sempre acceso, B")], size="80me,0min", extra=visible("[Djing],sides")),
        box(vol if left else vol[::-1], name="Center", size="60me,40me"),
    ], "vertical", "Channel", "84f,1me", visible("[Skin],show_4decks") if n > 2 else "")


def vu(key, size):
    return (f"<VuMeter><Size>{size}</Size><PathBack scalemode=\"STRETCH\">img/vu_bg.png</PathBack>"
            f"<PathVu scalemode=\"STRETCH\">img/vu.png</PathVu><Horizontal>false</Horizontal><PeakHoldSize>3</PeakHoldSize>"
            f"<PeakHoldTime>400</PeakHoldTime><PeakFallTime>20</PeakFallTime><PeakFallStep>1</PeakFallStep>{conn(key)}</VuMeter>")


def master():
    return box([label("MASTER", "Tiny", "56f,16f"), knob("[Master],gain", "", BLUE, "main_gain", True, 40),
                box([f"<StatusLight><Size>10f,6f</Size><PathStatusLight>img/clip1.svg</PathStatusLight><PathBack>img/clip0.svg</PathBack>{conn('[Djing],limiting')}</StatusLight>"
                     for side in ("left", "right")], name="Center", size="56f,7f"),
                box([vu("[Main],vu_meter_left", "10f,60me"), vu("[Main],vu_meter_right", "10f,60me")], name="Center", size="56f,60me")],
               "vertical", "Channel", "60f,1me")


def samples():
    pads = [f"<PushButton><ObjectName>Smp{i}</ObjectName><Tooltip>Suona il campione. Tasto destro: carica il brano scelto in libreria, o svuota se è pieno</Tooltip>"
            f"<Size>30me,23f</Size><NumberStates>2</NumberStates>"
            + "".join(f"<State><Number>{q}</Number><Text>{i + 1}</Text></State>" for q in (0, 1))
            + conn(f"[Djing],sample_{i + 1}", "<EmitOnPressAndRelease>true</EmitOnPressAndRelease><ButtonState>LeftButton</ButtonState><ConnectValueToWidget>false</ConnectValueToWidget>")
            + conn(f"[Djing],sample_{i + 1}_change", "<EmitOnPressAndRelease>true</EmitOnPressAndRelease><ButtonState>RightButton</ButtonState>")
            + conn(f"[Sampler{i + 1}],track_loaded", "<ConnectValueFromWidget>false</ConnectValueFromWidget>")
            + "</PushButton>" for i in range(8)]
    return box([label("CAMPIONI", "Tiny", "66f,23f"), *pads], name="Tiles", size="1me,27f", extra=visible("[Djing],show_samples"))


def parallel():
    row = lambda n: (f"<Visual><TooltipId>waveform_display</TooltipId><Group>[Channel{n}]</Group><Size>1me,34me</Size><BgColor>{WELL}</BgColor>{signal(COL[n])}"
                     f"<BeatColor>#ffffff</BeatColor><PlayPosColor>#ffffff</PlayPosColor><EndOfTrackColor>#ff5a5a</EndOfTrackColor>{marks(COL[n], True)}</Visual>")
    return box([row(1), row(2)], "vertical", "Tiles", "1me,72me", visible("[Djing],parallel"))


def settings():
    def row(text, hint, key):
        return box([label(text, "SetName", "112f,23f"), label(hint, "SetHint", "40me,23f"), switch(key)], name="Row", size="200me,23f")

    def switch(key):
        st = "".join(f'<State><Number>{i}</Number><Text></Text><Unpressed scalemode="STRETCH_ASPECT">img/sw{i}.svg</Unpressed>'
                     f'<Pressed scalemode="STRETCH_ASPECT">img/sw{i}.svg</Pressed></State>' for i in (0, 1))
        return (f"<PushButton><ObjectName>Switch</ObjectName><Size>36f,20f</Size><NumberStates>2</NumberStates>{st}"
                f"{conn(key, '<ButtonState>LeftButton</ButtonState>')}</PushButton>")

    pair = lambda name, key: box([label(name, "SetName", "112f,23f"), spacer(),
                                  choice("NORMALE", key, False, "66f,21f"), choice("SCRATCH", key, True, "66f,21f")], name="Row", size="200me,23f")
    resonance = box([label("Risonanza filtro", "SetName", "112f,23f"), slider("[Djing],filter_resonance", BLUE, True, "60me,20f"), switch("[Djing],filter_resonance_on")], name="Row", size="200me,23f")
    size = box([label("Grandezza", "SetName", "112f,23f"), label("dal prossimo avvio", "SetHint", "40me,23f"),
                button(["AUTO", "100%", "110%", "120%", "135%", "150%"], "[Djing],scale", "Blue1", "66f,20f", hint="Quanto è grande tutta la console. AUTO la adatta allo schermo")], name="Row", size="200me,23f")
    cols = [
        ("DECK", "SetA", [("4 deck", "apre C e D", "[Skin],show_4decks"), ("Copertine", "immagine del brano", "[Djing],covers"),
                          ("Titoli", "titolo e artista", "[Djing],titles"), ("Riga C e D", "per aprirli dal deck", "[Djing],drop"), ("Stem automatici", "calcola i brani nuovi", "[Djing],stems_auto"), ("Carico PC", "in alto, rosso se è troppo", "[Djing],load"), ("Analisi da sola", "BPM e tonalità, a deck fermi", "[Djing],auto_analysis")]),
        ("COMANDI", "SetB", [("Vinyl", "acceso scratch, spento jog", "[Djing],vinyl"), ("Fase e salti", "riga sotto il titolo", "[Djing],sync_row"),
                             ("Adatti", "tasto brani adatti", "[Djing],more_keys"), ("Pad", "gli 8 tasti", "[Djing],pads"), ("Pad avanzati", "note, salti, extra, griglia", "[Djing],more_pads"), ("Microfono", "voce sopra la musica", "[Djing],mic"), ("Nuove versioni", "avvisa in alto", "[Djing],update_check")]),
        ("MIXER", "SetD", [None, ("Inverti A e B", "crossfader al contrario", "[Mixer Profile],xFaderReverse"),
                           ("Cuffia divisa", "preascolto | master", "[Master],headSplit"), ("Effetti", "barra in alto", "[Skin],show_effectrack"), resonance, ("Lati crossfader", "A, B o sempre acceso", "[Djing],sides"), ("Limitatore", "il master non distorce", "[Djing],limiter")]),
        ("VISTA", "SetC", [("Campioni", "8 pad, con CATTURA", "[Djing],show_samples"), ("Panoramica", "brano intero", "[Djing],overview"), ("Parti", "intro, salita, drop, break", "[Djing],parts"),
                           ("Onde affiancate", "A sopra B", "[Djing],parallel"), ("Piatti", "scratch col mouse", "[Djing],platters"), ("Copertina grande", "con LIBRERIA aperta", "[Djing],big_cover"), size])]
    body = box([box([label(t, o, "150me,20f"), *[x if isinstance(x, str) else row(*x) if x else pair("Crossfader", "[Mixer Profile],xFaderCurve") for x in rows], spacer("1me,1me")], "vertical", "SetCol", "220me,1me") for t, o, rows in cols],
               name="Wide", size="1me,1me")
    return box([body], "vertical", "Lib", "1me,96me", visible("[Skin],show_settings"))


def effect(u):
    """L'effetto del deck u: ogni deck ha il suo."""
    g, slot, c = f"[EffectRack1_EffectUnit{u}]", f"[EffectRack1_EffectUnit{u}_Effect1]", FXCOL[u]
    full = f"[Djing],fx_full{u}"
    return box([
        label(LET[u], f"Tag{LET[u]}", "22f,24f"),
        button("ON", f"{g},group_[Channel{u}]_enable", f"Fx{u}", "44f,26f", hint=f"Accende l'effetto sul deck {LET[u]}"),
        button("‹", f"{slot},prev_effect", "Key", "22f,26f", False),
        f"<EffectSelector><EffectRack>1</EffectRack><EffectUnit>{u}</EffectUnit><Effect>1</Effect><Size>70me,26f</Size><MaximumSize>230,26</MaximumSize></EffectSelector>",
        button("›", f"{slot},next_effect", "Key", "22f,26f", False),
        button("", f"[Djing],fx_params{u}", f"Gear{u}", "26f,26f", icons=["gear0.svg", "gear1.svg"]),
        # una sola regolazione: quanto effetto. In Echo e Riverbero va dal brano al solo effetto.
        # Con 2 deck c'è posto per un cursore, con 4 una manopola
        *([box([box([slider(f"{slot},meta", c, True, "1me,26f", "EffectSlot_metaknob", "", "0.5")], name="Row", size="1me,26f", extra=visible(full)),
                box([slider(f"{g},mix", c, True, "1me,26f", "EffectUnit_mix", "", "0")], name="Row", size="1me,26f", extra=visible(full, True))],
               name="Row", size="90me,26f", extra=visible("[Skin],show_4decks", True))] if u < 3 else []),
        box([box([knob(f"{slot},meta", "", c, "EffectSlot_metaknob", True, 38)], size="38f,38f", extra=visible(full)),
             box([knob(f"{g},mix", "", c, "EffectUnit_mix", False, 38)], size="38f,38f", extra=visible(full, True))],
            size="38f,38f", extra=visible("[Skin],show_4decks")),
    ], name="Panel", size="210me,42f", extra=visible("[Skin],show_4decks") if u > 2 else "")


def effect_params(u):
    """Tutte le regolazioni dell'effetto dell'unita' u, su una riga."""
    slot = f"[EffectRack1_EffectUnit{u}_Effect1]"
    where = f"<EffectRack>1</EffectRack><EffectUnit>{u}</EffectUnit><EffectUnitGroup>[EffectRack1_EffectUnit{u}]</EffectUnitGroup><Effect>1</Effect>"
    name = lambda kind, i: (f"<{kind}Name><ObjectName>ParName</ObjectName><SizePolicy>me,f</SizePolicy><MinimumSize>30,20</MinimumSize><MaximumSize>120,20</MaximumSize>{where}"
                            f"<{kind}>{i}</{kind}><Alignment>left</Alignment><Elide>right</Elide></{kind}Name>")
    knobs = [box([f"<EffectParameterKnobComposed><Size>36f,36f</Size><Knob>img/knob.svg</Knob><BackPath>img/knob_bg.svg</BackPath>"
                  f"<MinAngle>-135</MinAngle><MaxAngle>135</MaxAngle>{where}<EffectParameter>{i}</EffectParameter><ArcRadius>15</ArcRadius>"
                  f"<ArcThickness>4</ArcThickness><ArcBgThickness>4</ArcBgThickness><ArcColor>{FXCOL[u]}</ArcColor><ArcBgColor>{LINE}</ArcBgColor>"
                  f"<ArcRoundCaps>true</ArcRoundCaps><ArcUnipolar>true</ArcUnipolar>{conn(f'{slot},parameter{i}')}</EffectParameterKnobComposed>",
                  name("EffectParameter", i)], name="Tiles", size="70me,38f", extra=visible(f"{slot},parameter{i}_loaded")) for i in range(1, 9)]
    states = "".join(f'<State><Number>{i}</Number><Text></Text><Unpressed scalemode="STRETCH_ASPECT">img/sw{i}.svg</Unpressed>'
                     f'<Pressed scalemode="STRETCH_ASPECT">img/sw{i}.svg</Pressed></State>' for i in (0, 1))
    switches = [box([f"<EffectPushButton><ObjectName>Switch</ObjectName><Size>36f,20f</Size><NumberStates>2</NumberStates>{where}"
                     f"<EffectButtonParameter>{i}</EffectButtonParameter>{states}{conn(f'{slot},button_parameter{i}', '<ButtonState>LeftButton</ButtonState>')}</EffectPushButton>",
                     name("EffectButtonParameter", i)], name="Row", size="70me,38f", extra=visible(f"{slot},button_parameter{i}_loaded")) for i in range(1, 5)]
    return box([label(LET[u], f"Tag{LET[u]}", "22f,20f"), *knobs, *switches], name="Params", size="1me,46f", extra=visible(f"[Djing],fx_params{u}"))


def microphone():
    ready = "[Microphone],input_configured"
    return box([
        box([button("MIC", "[Microphone],talkover", "Rec", "44f,23f", hint="Microfono. Un tocco lo accende o lo spegne, tenuto premuto resta acceso finché lasci"),
             knob("[Microphone],pregain", "", BLUE, "microphone_pregain", True, 30),
             f"<VuMeter><Size>44f,8f</Size><PathBack scalemode=\"STRETCH\">img/bar_bg.svg</PathBack><PathVu scalemode=\"STRETCH\">img/bar.svg</PathVu><Horizontal>true</Horizontal>"
             f"<PeakHoldSize>0</PeakHoldSize><PeakHoldTime>0</PeakHoldTime><PeakFallTime>0</PeakFallTime><PeakFallStep>0</PeakFallStep>{conn('[Microphone],vu_meter')}</VuMeter>",
             button(["ABBASSA", "ABBASSA", "ABBASSA"], "[Master],talkoverDucking", "Blue", "66f,23f", hint="Quando parli la musica si abbassa da sola"),
             knob("[Master],duckStrength", "", BLUE, "talkover_duck_strength", False, 30)], name="Row", size="250f,34f", extra=visible(ready)),
        box([button("MIC", "[Djing],preferences", "Key", "44f,23f", False, hint="Scegli l'ingresso del microfono"),
             label("Scegli l'ingresso in Attrezzatura", "Tiny", "196f,23f")], name="Row", size="250f,34f", extra=visible(ready, True)),
    ], name="Row", size="250f,34f")


def preview():
    """Ascolto di un brano dalla libreria, in cuffia, senza metterlo in un deck."""
    g = "[PreviewDeck1]"
    return box([
        button("", f"{g},play", "Play", "34f,24f", icons=["play.svg", "pause.svg"], hint="Anteprima in cuffia"),
        f"<Overview><Group>{g}</Group><Size>40me,24f</Size><BgColor>{WELL}</BgColor><PlayedOverlayColor>#99050607</PlayedOverlayColor>{signal(BLUE)}<PlayPosColor>#ffffff</PlayPosColor>"
        f"{conn(g + ',playposition', '<EmitOnDownPress>false</EmitOnDownPress>')}</Overview>",
        knob(f"{g},pregain", "", BLUE, "pregain", True, 24),
        button("×", f"{g},eject", "Key", "22f,24f", False, hint="Chiudi l'anteprima"),
    ], name="Row", size="160me,26f", extra=visible(f"{g},track_loaded"))


def main():
    IMG.mkdir(parents=True, exist_ok=True)
    top = box([
        "<StatusLight><Size>34f,34f</Size><PathStatusLight>img/logo.svg</PathStatusLight><PathBack>img/logo.svg</PathBack></StatusLight>",
        label("Djing", "Logo", "78f,40f"),
        button("4 DECK", "[Skin],show_4decks", "Nav", "64f,30f"),
        button("EFFETTI", "[Skin],show_effectrack", "Nav", "72f,30f"),
        button("LIBRERIA", "[Skin],show_maximized_library", "Nav", "78f,30f"),
        button("IMPOSTAZIONI", "[Skin],show_settings", "Nav", "104f,30f"),
        spacer(),
        box([label("PC", "Tiny", "18f,23f"), f"<VuMeter><Size>54f,8f</Size><PathBack scalemode=\"STRETCH\">img/bar_bg.svg</PathBack><PathVu scalemode=\"STRETCH\">img/bar.svg</PathVu><Horizontal>true</Horizontal>"
             f"<PeakHoldSize>0</PeakHoldSize><PeakHoldTime>0</PeakHoldTime><PeakFallTime>0</PeakFallTime><PeakFallStep>0</PeakFallStep>{conn('[App],audio_latency_usage')}</VuMeter>",
             f"<StatusLight><Size>10f,6f</Size><PathStatusLight>img/clip1.svg</PathStatusLight><PathBack>img/clip0.svg</PathBack>{conn('[App],audio_latency_overload')}</StatusLight>"],
            name="Row", size="96f,23f", extra=visible("[Djing],load")),
        box([label("ANALISI", "Tiny", "48f,23f"), f"<Number><ObjectName>Soft</ObjectName><Tooltip>Brani che aspettano BPM e tonalità. Va avanti a deck fermi</Tooltip><Size>40f,23f</Size><NumberOfDigits>0</NumberOfDigits><Alignment>left</Alignment>{conn('[Djing],analysis_left')}</Number>"],
            name="Row", size="92f,23f", extra=visible("[Djing],analysis_left")),
        box([button("AGGIORNA", "[Djing],update_download", "Lime1", "76f,23f", False, hint="C'è una versione nuova di Djing: tocca per scaricarla")], size="76f,23f", extra=visible("[Djing],update")),
        box([button("AIR+", "[Djing],controller_keys", "AirOn", "46f,23f", False, hint="Collegato. Tocca per cambiare i tasti")], size="46f,23f", extra=when("[Djing],controller", 1)),
        box([button("AIR+ ?", "[Djing],controller_help", "Amber1", "58f,23f", False, hint="L'AIR+ non risponde: tocca per sapere perché")], size="58f,23f", extra=when("[Djing],controller", 2)),
        button("AUTOMIX", "[AutoDJ],enabled", "Blue", "76f,23f"),
        box([button("MIX ORA", "[AutoDJ],fade_now", "Key", "68f,23f", False, hint="Passa subito al prossimo brano")], size="68f,23f", extra=visible("[AutoDJ],enabled")),
        button("REC", "[Recording],toggle_recording", "Rec", "56f,23f", display="[Recording],status"),
        box(["<RecordingDuration><ObjectName>Soft</ObjectName><Size>62f,34f</Size><InactiveText>--:--</InactiveText><Alignment>left</Alignment></RecordingDuration>"], size="62f,34f", extra=visible("[Recording],status")),
        label("Master", "Soft", "52f,34f"),
        f"<NumberBpm><ObjectName>Big</ObjectName><Size>76f,34f</Size><NumberOfDigits>1</NumberOfDigits><Alignment>right</Alignment>{conn('[InternalClock],bpm')}</NumberBpm>",
        label("BPM", "Soft", "34f,34f"),
        "<Time><ObjectName>Big</ObjectName><Size>92f,34f</Size><ShowSeconds>false</ShowSeconds></Time>",
    ], name="Top", size="1me,36f")
    fx = box([effect(u) for u in LET], name="Row", size="1me,42f", extra=visible("[Skin],show_effectrack"))
    params = box([effect_params(u) for u in LET], "vertical", "Tight", "1me,min", visible("[Skin],show_effectrack"))
    mixer = box([channel(3), channel(1), master(), channel(2), channel(4)], name="Mixer", size="-1min,1me")
    decks = box([box([deck(1), deck(3)], "vertical", "Col", "430me,1me"), mixer,
                 box([deck(2), deck(4)], "vertical", "Col", "430me,1me")], name="Row", size="1me,1me")
    cross = box([
        box([button("TUTTE LE IMPOSTAZIONI", "[Djing],preferences", "Blue1", "160f,23f", False), button("TASTI AIR+", "[Djing],controller_keys", "Key", "84f,23f", False, hint="Cambia cosa fanno i tasti del controller"), button("TASTIERA", "[Djing],keyboard", "Key", "78f,23f", False, hint="Cosa fanno i tasti del computer"), spacer()], size="340f,23f",
            extra=visible("[Skin],show_settings")),
        box([box([microphone()], size="250f,34f", extra=visible("[Djing],mic"))], size="250f,34f", extra=visible("[Skin],show_settings", True)), spacer(), label("A", "TagA", "20f,18f"), slider("[Master],crossfader", INK, True, "300f,28f", "crossfader"),
        label("B", "TagB", "20f,18f"),
        spacer(),
        label("CUFFIA", "Tiny", "50f,22f"), label("mix", "Tiny", "30f,22f"), knob("[Master],headMix", "", BLUE, "headMix", True, 30),
        label("volume", "Tiny", "48f,22f"), knob("[Master],headGain", "", BLUE, "headphone_gain", True, 30), box([], size="12f,22f"),
    ], name="Slim", size="1me,34f")
    lib = box(["<Splitter><ObjectName>LibSplit</ObjectName><Orientation>horizontal</Orientation><SizePolicy>me,me</SizePolicy>"
               "<SplitSizesConfigKey>[Djing],lib_split</SplitSizesConfigKey><SplitSizes>2,8</SplitSizes><Children>"
               + box([box(["<SearchBox></SearchBox>", button("", "[PreviewDeck1],LoadSelectedTrackAndPlay", "Key", "34f,28f", False, icons=["listen.svg"], hint="Ascolta in cuffia il brano scelto, senza metterlo in un deck")], name="Row", size="160me,30f"), preview(), "<LibrarySidebar></LibrarySidebar>",
                      box([box(["<CoverArt><Size>120me,150f</Size><DefaultCover>skin:img/cover.svg</DefaultCover></CoverArt>"], size="160me,0min", extra=visible("[Djing],big_cover"))], size="160me,0min", extra=visible("[Skin],show_maximized_library"))], "vertical", "Stack", "160me,40me")
               + f"<Library><ShowButtonText>true</ShowButtonText><TrackTableBackgroundColorOpacity>0.12</TrackTableBackgroundColorOpacity><SignalColor>{COL[1]}</SignalColor></Library>"
               + "</Children></Splitter>"], "vertical", "", "1me,90me", visible("[Djing],matches", True))
    lib = box([lib, box(["<DjingMatches><SizePolicy>me,me</SizePolicy></DjingMatches>"], "vertical", "", "1me,90me", visible("[Djing],matches"))],
              "vertical", "Lib", "1me,96me", visible("[Skin],show_settings", True))
    upper = box([fx, params, samples(), parallel(), decks, cross], "vertical", "Rows", "1me,455me", visible("[Skin],show_maximized_library", True))
    split = ("<Splitter><ObjectName>MainSplit</ObjectName><Orientation>vertical</Orientation><SizePolicy>me,me</SizePolicy>"
             "<SplitSizesConfigKey>[Djing],main_split2</SplitSizesConfigKey><SplitSizes>1260,740</SplitSizes><Collapsible>0,0</Collapsible>"
             f"<Children>{upper}{box([lib, settings()], size='1me,128me')}</Children></Splitter>")
    attrs = {"[App],num_decks": 4, "[App],num_samplers": 8, "[App],num_preview_decks": 1,
             "[Skin],show_maximized_library": 0, "[Skin],show_settings": 0, "[Controls],ShowDurationRemaining": 1}
    keep = {"[Skin],show_4decks": 0, "[Skin],show_effectrack": 1, **{f"[Djing],{k}": 1 for k in ("covers", "titles", "sync_row", "overview", "parts", "pads")}, "[Djing],show_samples": 0, "[Djing],more_keys": 0, "[Djing],platters": 0, "[Djing],more_pads": 0, "[Djing],drop": 0, "[Djing],parallel": 0,
            "[Djing],load": 0, "[Djing],mic": 0, "[Djing],sides": 0, "[Djing],big_cover": 0}
    attrs |= {f"[EffectRack1_EffectUnit{u}],group_[{t}]_enable": 0 for u in range(1, 5)
              for t in ("Channel1", "Channel2", "Channel3", "Channel4", "Master", "MasterOutput", "BusLeft", "BusCenter", "BusRight", "BusTalkover")}
    attrs |= {f"[EffectRack1_EffectUnit{u}_Effect1],enabled": 1 for u in LET}
    attrs |= {f"[EffectRack1_EffectUnit{u}],enabled": 1 for u in LET}
    keep |= {f"[Djing],pad_{k}{n}": int(k == "cue") for n in (1, 2) for k in ("cue", "loop", "roll", "slice", "stem", "stemfx", "note", "jump", "extra", "grid")}
    xml = "<!DOCTYPE skin>\n<skin><manifest><title>Djing</title><author>marco90-cyber</author><version>0.1.0</version>" \
          "<description>Console Djing a 2 o 4 deck</description><language>it</language><license>GPL-2.0-or-later</license><attributes>" \
        + "".join(f'<attribute config_key="{k}">{v}</attribute>' for k, v in attrs.items()) \
        + "".join(f'<attribute persist="{"false" if "pad_" in k else "true"}" config_key="{k}">{v}</attribute>' for k, v in keep.items()) \
        + "</attributes></manifest><ObjectName>Djing</ObjectName>" \
          '<Style src="skin:style.qss" src-linux="skins:default-menu-styles-linux.qss" src-windows="skins:default-menu-styles-windows.qss"/>' \
          f"<MinimumSize>1240,600</MinimumSize><SizePolicy>me,me</SizePolicy><Layout>vertical</Layout><Children>{top}{split}</Children></skin>"
    from xml.dom import minidom
    (OUT / "skin.xml").write_text("\n".join(l for l in minidom.parseString(xml).toprettyxml(indent=" ").split("\n")[1:] if l.strip()) + "\n", encoding="utf-8")
    svg()
    (OUT / "style.qss").write_text(qss(), encoding="utf-8")


def svg():
    def w(name, wd, h, body):
        (IMG / name).write_text(f'<svg xmlns="http://www.w3.org/2000/svg" width="{wd}" height="{h}" viewBox="0 0 {wd} {h}">{body}</svg>\n')
    w("logo.svg", 34, 34, f'<path d="M7 7h9a10 10 0 0 1 0 20H7z" fill="none" stroke="{INK}" stroke-width="3" stroke-linejoin="round"/><path d="M12 13v8M17 11v12M22 14v6" stroke="{AMBER}" stroke-width="2.6" stroke-linecap="round"/>')
    w("knob.svg", 44, 44, '<path d="M22 11v8" stroke="#fff" stroke-width="2.6" stroke-linecap="round"/>')
    w("knob_bg.svg", 44, 44, '<defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#3a3d45"/><stop offset="1" stop-color="#1b1d22"/></linearGradient></defs><circle cx="22" cy="22" r="13" fill="url(#g)" stroke="#000" stroke-width="1"/>')
    w("play.svg", 58, 32, '<path d="M23 9l13 7-13 7z" fill="#0b0c0e"/>')
    w("pause.svg", 58, 32, '<path d="M23 9h4v14h-4zM31 9h4v14h-4z" fill="#0b0c0e"/>')
    w("sw0.svg", 40, 22, '<rect x="1" y="1" width="38" height="20" rx="10" fill="#2b2e35"/><circle cx="11" cy="11" r="7.5" fill="#a3a9b4"/>')
    w("sw1.svg", 40, 22, f'<rect x="1" y="1" width="38" height="20" rx="10" fill="{BLUE}"/><circle cx="29" cy="11" r="7.5" fill="#fff"/>')
    w("platter.svg", 110, 110, '<circle cx="55" cy="55" r="54" fill="#0c0d10" stroke="#3a3e47"/>' + "".join(f'<circle cx="55" cy="55" r="{q}" fill="none" stroke="#1d2025"/>' for q in range(32, 53, 4)))
    w("needle.svg", 110, 110, f'<path d="M55 4v22" stroke="{AMBER}" stroke-width="4" stroke-linecap="round"/><circle cx="55" cy="55" r="3" fill="#fff"/>')
    w("ghost.svg", 110, 110, '<path d="M55 4v22" stroke="#fff" stroke-opacity=".4" stroke-width="4" stroke-linecap="round"/>')
    w("mask.svg", 110, 110, '<circle cx="55" cy="55" r="54" fill="#0c0d10" fill-opacity=".35"/>')
    w("cover.svg", 84, 84, f'<rect width="84" height="84" rx="8" fill="#1c1f24"/><circle cx="42" cy="42" r="25" fill="none" stroke="{LINE}" stroke-width="3"/><circle cx="42" cy="42" r="7" fill="{LINE}"/>')
    gear = "".join(f'<rect x="11.6" y="3" width="2.8" height="4" rx=".8" transform="rotate({a} 13 11.5)"/>' for a in range(0, 360, 45))
    for i, k in enumerate(("#d3d7de", "#0b0c0e")):
        w(f"gear{i}.svg", 26, 23, f'<g fill="{k}">{gear}</g><circle cx="13" cy="11.5" r="4.6" fill="none" stroke="{k}" stroke-width="2.6"/>')
    w("phase.svg", 120, 23, f'<rect x="2" y="9" width="116" height="5" rx="1" fill="{LINE}"/><rect x="55" y="7" width="10" height="9" rx=".6" fill="{LIME}"/>')
    w("phase_mark.svg", 6, 23, '<rect x="1" y="3" width="4" height="17" rx="2" fill="#fff"/>')
    w("bar_bg.svg", 200, 8, f'<rect width="200" height="8" rx="4" fill="{LINE}"/>')
    w("bar.svg", 200, 8, f'<rect width="200" height="8" rx="4" fill="{BLUE}"/>')
    w("clip0.svg", 10, 6, '<rect width="10" height="5" rx="1.5" fill="#23262c"/>')
    w("clip1.svg", 10, 6, f'<rect width="10" height="5" rx="1.5" fill="{RED}"/>')
    w("listen.svg", 26, 20, f'<path d="M5 13v-3a8 8 0 0 1 16 0v3" fill="none" stroke="#d3d7de" stroke-width="2"/><rect x="3.4" y="11" width="4.6" height="6.4" rx="1.6" fill="#d3d7de"/><rect x="18" y="11" width="4.6" height="6.4" rx="1.6" fill="#d3d7de"/>'
      '<path d="M11 8.6v5.6l5-2.8z" fill="#d3d7de"/>')
    w("preview0.svg", 20, 20, f'<path d="M6 4.5v11l9-5.5z" fill="{INK}"/>')
    w("preview1.svg", 20, 20, f'<rect x="5" y="4.5" width="3.6" height="11" rx="1" fill="{BLUE}"/><rect x="11.4" y="4.5" width="3.6" height="11" rx="1" fill="{BLUE}"/>')
    w("beat0.svg", 12, 12, '<circle cx="6" cy="6" r="3.5" fill="#2b2e35"/>')
    w("beat1.svg", 12, 12, f'<circle cx="6" cy="6" r="4.5" fill="{LIME}"/>')
    phones = lambda c: f'<g fill="none" stroke="{c}" stroke-width="2" stroke-linecap="round"><path d="M36 14v-2a8 8 0 0 1 16 0v2"/><path d="M37 13v4M51 13v4" stroke-width="3.4"/></g>'
    w("phones0.svg", 88, 22, phones("#d3d7de"))
    w("phones1.svg", 88, 22, phones("#0b0c0e"))
    w("groove_v.svg", 28, 100, f'<rect x="12.5" y="4" width="3" height="92" rx="1.5" fill="{LINE}"/>')
    w("groove_h.svg", 100, 30, f'<rect x="4" y="13.5" width="92" height="3" rx="1.5" fill="{LINE}"/>')
    w("handle_v.svg", 24, 12, '<rect x=".5" y=".5" width="23" height="11" rx="2" fill="#d8dbe1" stroke="#000"/><path d="M3 6h18" stroke="#0b0c0e" stroke-width="1.6"/>')
    w("handle_h.svg", 12, 24, '<rect x=".5" y=".5" width="11" height="23" rx="2" fill="#d8dbe1" stroke="#000"/><path d="M6 3v18" stroke="#0b0c0e" stroke-width="1.6"/>')
    seg = lambda y: (255, 75, 58) if y < 16 else (255, 171, 46) if y < 44 else (53, 208, 127)
    png("vu_bg.png", 10, 200, lambda y: (40, 43, 50) if y % 5 < 3 else (5, 6, 7))
    png("vu.png", 10, 200, lambda y: seg(y) if y % 5 < 3 else (5, 6, 7))


def png(name, wd, h, color):
    rows = b"".join(b"\0" + bytes(color(y)) * wd for y in range(h))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    (IMG / name).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", wd, h, 8, 2, 0, 0, 0))
                             + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def qss():
    s = f"""/* Generato da tools/gen_skin.py */
WMainMenuBar {{ color: {INK}; background: {BG}; }}
WMainMenuBar::item:selected {{ background: {KEY}; }}
#Djing, #Rows, #Col {{ background: {BG}; }}
#Djing {{ font-family: "Figtree", "Segoe UI", "Open Sans", sans-serif; font-size: 12px; color: {INK}; padding: 6px; qproperty-layoutSpacing: 5; }}
#Rows, #Col {{ qproperty-layoutSpacing: 5; }}
#Row {{ qproperty-layoutSpacing: 5; }}
#Top {{ qproperty-layoutSpacing: 8; padding: 0 6px; }}
#Stack {{ qproperty-layoutSpacing: 5; }}
#Tight {{ qproperty-layoutSpacing: 0; }}
#Center {{ qproperty-layoutSpacing: 2; qproperty-layoutAlignment: 'AlignHCenter'; }}
#Channel {{ qproperty-layoutSpacing: 1; qproperty-layoutAlignment: 'AlignHCenter'; }}
#Panel, #Deck, #Mixer, #Lib {{ background: {PANEL}; border: 1px solid #25282e; border-radius: 7px; }}
#Panel {{ padding: 4px 8px; qproperty-layoutSpacing: 6; }}
#Slim {{ background: {PANEL}; border: 1px solid #25282e; border-radius: 7px; padding: 0 10px; qproperty-layoutSpacing: 8; }}
#Tiles {{ qproperty-layoutSpacing: 2; }}
#Deck {{ padding: 6px; qproperty-layoutSpacing: 4; }}
#Mixer {{ padding: 7px 5px; qproperty-layoutSpacing: 2; }}
#Lib {{ padding: 6px; }}
#DeckIn {{ qproperty-layoutSpacing: 5; }}
#Seg {{ background: {WELL}; border-radius: 4px; qproperty-layoutSpacing: 0; }}
#Drop {{ border: 1px dashed {LINE}; border-radius: 5px; qproperty-layoutSpacing: 6; qproperty-layoutAlignment: 'AlignCenter'; }}
WLabel, WTrackProperty, WNumber, WNumberPos, WNumberRate, WKey, WTime {{ color: {INK}; background: transparent; }}
#Tiny {{ color: {SOFT}; font-size: 11px; font-weight: 600; }}
#Switch, #Switch:hover {{ background: transparent; }}
#SetName {{ font-size: 13px; font-weight: 600; }}
#SetCol {{ qproperty-layoutSpacing: 2; }}
#Wide {{ qproperty-layoutSpacing: 26; }}
#Soft, #SoftRight {{ color: {SOFT}; font-size: 12px; }}
#Title {{ font-size: 16px; font-weight: 600; }}
#Big {{ font-size: 19px; font-weight: 600; }}
#Logo {{ font-size: 19px; font-weight: bold; }}
#KeyTag {{ font-size: 12px; font-weight: bold; color: #0b0c0e; background: {PINK}; border-radius: 4px; }}
WPushButton {{ font-size: 12px; font-weight: 600; color: #d3d7de; background: {KEY}; border: 0; border-radius: 4px; }}
WPushButton:hover {{ background: #2d3139; }}
WPushButton[pressed="true"] {{ background: {LINE}; }}
#Nav {{ background: transparent; border-radius: 0; border-bottom: 2px solid transparent; }}
#Nav[displayValue="1"] {{ color: #ffffff; border-bottom: 2px solid {BLUE}; }}
#Blue1, #Blue1:hover {{ background: {BLUE}; color: #0b0c0e; }}
#LibraryPreviewButton {{ background: transparent; border: 0; padding: 0; }}
#LibraryPreviewButton:!checked {{ image: url(skin:/img/preview0.svg); }}
#LibraryPreviewButton:checked {{ image: url(skin:/img/preview1.svg); }}
#Side {{ font-size: 11px; background: #1c1f24; color: {SOFT}; }}
#Side[displayValue="0"], #Side[displayValue="2"] {{ color: {INK}; background: {LINE}; }}
#Lime1, #Lime1:hover {{ font-size: 11px; background: #1c1f24; border-top: 2px solid {LIME}; color: {INK}; }}
#Lime1[pressed="true"] {{ background: {LIME}; color: #0b0c0e; }}
#Amber1, #Amber1:hover {{ background: {AMBER}; color: #0b0c0e; }}
#Small, #SmallOn {{ font-size: 11px; background: transparent; color: {SOFT}; }}
#SmallOn[displayValue="1"] {{ background: {INK}; color: #0b0c0e; }}
#Small:hover {{ background: {KEY}; color: {INK}; }}
#AirOn {{ font-size: 11px; font-weight: bold; color: #0b0c0e; background: {LIME}; border-radius: 4px; }}
#Preset, #FxS1, #FxS2, #FxS3, #FxS4 {{ font-size: 11px; background: #1c1f24; }}
#MatchesTitle {{ font-size: 14px; font-weight: 600; }}
#Lib QTreeWidget {{ font-size: 13px; color: {INK}; background: {PANEL}; alternate-background-color: #191b20; border: 0; outline: 0; selection-background-color: #274e86; selection-color: #ffffff; }}
#Lib QTreeWidget::item {{ padding: 2px 0; }}
#Preset[displayValue="1"] {{ background: {LINE}; color: #ffffff; }}
#Params {{ background: {PANEL}; border: 1px solid #25282e; border-radius: 7px; padding: 3px 8px; qproperty-layoutSpacing: 8; }}
#ParName {{ font-size: 13px; color: {INK}; }}
#SetHint {{ font-size: 12px; color: {SOFT}; }}
#FilterFx {{ font-size: 11px; background: transparent; color: {SOFT}; }}
#FilterFx:hover {{ background: {KEY}; }}
#FilterFx[displayValue="1"], #FilterFx[displayValue="2"], #FilterFx[displayValue="3"], #FilterFx[displayValue="4"] {{ color: {AMBER}; font-weight: bold; }}
#Kill {{ font-size: 11px; background: transparent; color: {SOFT}; }}
#Kill:hover {{ background: {KEY}; }}
#Kill[displayValue="1"] {{ background: {RED}; color: #0b0c0e; }}
#Phones[displayValue="1"] {{ background: {BLUE}; }}
#Left {{ font-size: 21px; font-weight: 600; }}
#Left[highlight="1"] {{ color: {RED}; }}
#Empty {{ font-size: 13px; color: {SOFT}; }}
#Tab {{ background: transparent; color: {SOFT}; }}
#Tab[displayValue="1"] {{ background: {LINE}; color: #ffffff; }}
#Play, #Play:hover {{ background: {LIME}; }}
#Blue[displayValue="1"], #Blue[displayValue="2"] {{ background: {BLUE}; color: #0b0c0e; }}
#Amber[displayValue="1"] {{ background: {AMBER}; color: #0b0c0e; }}
#Lime[displayValue="1"] {{ background: {LIME}; color: #0b0c0e; }}
#Pink[displayValue="1"] {{ background: {PINK}; color: #0b0c0e; }}
#Rec[displayValue="1"], #Rec[displayValue="2"] {{ background: {RED}; color: #0b0c0e; }}
#Hotcue {{ font-size: 14px; background: #1c1f24; border-top: 2px solid {LINE}; border-radius: 4px; }}
#Hotcue[light="true"] {{ color: #0b0c0e; }}
#Hotcue[dark="true"] {{ color: #ffffff; }}
WBeatSpinBox {{ font-size: 13px; font-weight: bold; color: {INK}; background: {WELL}; border: 0; border-radius: 4px; padding: 0 3px; selection-background-color: {LINE}; }}
WBeatSpinBox::up-button, WBeatSpinBox::down-button {{ width: 0; }}
WEffectSelector, WEffectChainPresetSelector, WComboBox {{ font-size: 14px; font-weight: 600; color: {INK}; background: {KEY}; border: 0; border-radius: 4px; padding: 2px 8px; }}
WEffectSelector::drop-down {{ border: 0; width: 18px; }}
WEffectSelector QAbstractItemView {{ color: {INK}; background: {KEY}; selection-background-color: {LINE}; border: 0; }}
WSearchLineEdit {{ font-size: 13px; color: {INK}; background: {WELL}; border: 1px solid #25282e; border-radius: 5px; padding: 5px 8px; selection-background-color: {LINE}; }}
WSearchLineEdit QToolButton {{ background: transparent; border: 0; }}
WSearchLineEdit::drop-down {{ border: 0; width: 18px; }}
WLibrarySidebar, WTrackTableView, WLibraryTextBrowser {{ font-size: 13px; color: {INK}; background: {PANEL}; alternate-background-color: #191b20; border: 0; outline: 0; selection-background-color: #274e86; selection-color: #ffffff; }}
WLibrarySidebar::item {{ padding: 3px 2px; }}
WTrackTableView {{ qproperty-trackPlayedColor: #8a909c; }}
WLibrarySidebar::item:selected, WTrackTableView::item:selected {{ background: #274e86; color: #ffffff; }}
QHeaderView {{ background: {PANEL}; border: 0; }}
QHeaderView::section {{ font-size: 12px; color: {SOFT}; background: {PANEL}; border: 0; border-bottom: 1px solid #25282e; padding: 4px 6px; }}
QSplitter::handle {{ background: transparent; }}
#MainSplit::handle {{ height: 5px; }}
#LibSplit::handle {{ width: 6px; }}
QScrollBar {{ background: transparent; border: 0; }}
QScrollBar:vertical {{ width: 9px; }}
QScrollBar:horizontal {{ height: 9px; }}
QScrollBar::handle {{ background: {LINE}; border-radius: 4px; min-height: 30px; min-width: 30px; }}
QScrollBar::add-line, QScrollBar::sub-line {{ width: 0; height: 0; }}
QScrollBar::add-page, QScrollBar::sub-page {{ background: transparent; }}
#Lib QLabel, #Lib QRadioButton, #Lib QCheckBox {{ color: {INK}; }}
#Lib #SetHint {{ font-size: 11px; color: {SOFT}; }}
#Lib #SetA {{ font-weight: bold; color: #ff6250; }}
#Lib #SetB {{ font-weight: bold; color: #45d6b5; }}
#Lib #SetC {{ font-weight: bold; color: #a98bff; }}
#Lib #SetD {{ font-weight: bold; color: {BLUE}; }}
#Lib QPushButton {{ color: {INK}; background: {KEY}; border: 0; border-radius: 4px; padding: 4px 9px; }}
#Lib QPushButton:checked {{ color: #0b0c0e; background: {BLUE}; }}
"""
    for n, L in LET.items():
        s += (f"#Letter{L} {{ font-size: 30px; font-weight: bold; color: {COL[n]}; }}\n"
              f"#Tag{L} {{ font-size: 13px; font-weight: bold; color: #0b0c0e; background: {COL[n]}; border-radius: 4px; }}\n")
    for u, c in FXCOL.items():
        s += (f"#Fx{u}[displayValue=\"1\"], #FxS{u}[displayValue=\"1\"], #Gear{u}[displayValue=\"1\"] {{ background: {c}; color: #0b0c0e; }}\n"
              f"#Fx{u} {{ font-weight: bold; }}\n")
    for i, c in enumerate(PADS):
        s += f"#Smp{i} {{ background: #1c1f24; border-bottom: 2px solid {c}; }}\n#Smp{i}[displayValue=\"1\"], #Smp{i}[pressed=\"true\"] {{ background: {c}; color: #0b0c0e; }}\n"
        for name, size in (("Pad", ""), ("Mini", " font-size: 10px;")):
            s += (f"#{name}{i} {{ background: #1c1f24; border-top: 2px solid {c};{size} }}\n"
                  f"#{name}{i}[displayValue=\"1\"], #{name}{i}[pressed=\"true\"] {{ background: {c}; color: #0b0c0e; }}\n")
    for i, c in enumerate(("#ff6250", "#4b93ff", "#45d6b5", "#ffd24a"), 1):
        s += f"#Stem{i} {{ background: {c}; color: #0b0c0e; }}\n#Stem{i}[displayValue=\"1\"] {{ background: #1c1f24; color: {SOFT}; }}\n"
    return s


if __name__ == "__main__":
    main()
