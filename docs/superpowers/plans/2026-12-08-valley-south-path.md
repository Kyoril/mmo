# Tal-Umbau, Plan 1: Der Südweg (Waldufer, Backwater, Fähre) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Der Südweg aus dem Regionskonzept ist spielbar: Waldufer und Backwater mit Orten, Menschen und
Quests für Level 5 → 7, die Fähre bei Old Tam in beide Richtungen und ein zweiter Eingang in die
Haven-Straßen-Kette am Westufer.

**Architecture:** Reine Inhaltsarbeit auf `map 0` (Development) plus Daten in `data/editor` und
`data/client`: Atlas-Orte, Dressing-Pässe, NPCs, Kreaturen, Quests, Gossip, Trigger, Kamerafahrt. Die
Fähre nutzt vorhandene Bausteine (Gossip-Aktion `Trigger` = 4, Trigger-Aktionen `Teleport` = 22 und
`PlayCutscene` = 42); eine Engine-Änderung ist nicht geplant. Der Plan ist **rein additiv**: nichts
Bestehendes wird entfernt, damit jeder Merge über Nacht live gehen kann.

**Tech Stack:** protobuf-Daten über die Content-Skills (`mmo-npc-designer`, `mmo-quest-creator`,
`world-dresser`), worldkit (`tools/world`), `mmo_edit --capture-view`, E2E-Harness (`tools/e2e`), Python-
Guard-Test unter `tools/tests`.

**Spec:** `docs/superpowers/specs/2026-12-08-falwyn-valley-concept-design.md`

**Folgepläne (nicht Teil dieses Plans):**
- Plan 2 „Nordweg“: Briarwatch als Dorf, Wegstation und Wachturm neu, Stilllegung von q25–q30, q41–q47,
  q54, q55, neuer Barrowfield-Einstieg statt q48, Umstellung von q35/q37/q39, Maren Duskvale ans Waldufer.
- Plan 3 „Optik“: visuelle Überarbeitung des ganzen Tals anhand der Bilderserie aus Task 1.

## Global Constraints

- Branch `feature/valley-south-path` von `develop`, Worktree `D:/mmo-valley-south-path` (H: ist knapp).
  Nie die Daten-Checkouts von `H:/mmo` bearbeiten; Platzierungen nur gegen die Daten des Worktrees prüfen
  (H:/mmo kann uncommittete Gelände-WIP haben, Höhen weichen dann ab).
- Einmal-Skripte gehören ins Scratchpad der Session, nie nach `tools/`, nie committen.
- Norden ist −Z. Richtungswörter in Texten gegen `render_map.py` prüfen.
- Ton: einladend, hell, alltäglich; „praktisch, trocken, menschlich“. Kein zerstörtes Land.
- Jede Quest endet mit einer Abgabe; jede Quest setzt `rewardxp` **und** `rewardclassxp`; keine grauen
  Gegenstände als Belohnung oder Sammelobjekt.
- Alle Texte lokalisiert (`LocalizedString`) in jeder Locale; deutsch mit Ihr/Euch/Euer.
- Quest-Ziele höchstens 250 m vom Questgeber (`report.py` meldet sonst `source_far`).
- Höchstens die Hälfte der Südweg-Quests ist reines „töte X“ / „sammle X“.
- Szenen gezielt setzen, keine bunten Asset-Haufen; nacktes Gelände ist nicht „fertig“.
- Höhlen und geschlossene Orte nur als WMO (in diesem Plan nicht vorgesehen).
- Nichts entfernen oder umnummerieren; neue IDs immer vom nächsten freien Wert.
- Keine Protokolländerung, keine Änderung am Material-Compiler.

## Review Focus

- **Fähre im Kampf, tot (Geist) oder im Gleitflug:** Die Überfahrt verweigert sich mit einer
  verständlichen Meldung, statt den Spieler aus dem Kampf zu teleportieren. Test in Task 3.
- **Verbindungsabbruch während der Überfahrt:** Der Spieler steht danach am Zielufer, nie im Fluss. Der
  Teleport ist der maßgebliche Schritt, die Kamerafahrt nur Bild. Test in Task 3.
- **Ankunft per Fähre mitten in der Haven-Straßen-Kette** (q80 angenommen, an der Crossroads Inn
  gestartet): Die Kette lässt sich von der Südseite aus normal weiterspielen. Guard-Test in Task 7.
- **Spieler, der zuerst den Nordweg nimmt und mit Level 7–8 den Südweg nachholt:** Quests sind annehmbar,
  geben noch XP, keine Sackgasse durch Voraussetzungen vom Nordweg. Guard-Test in Task 6.
- **Gruppe an der Fähre:** Jeder setzt selbst über; niemand wird ungefragt mitgezogen. Test in Task 3.

---

### Task 1: Worktree, Build und Bilderserie „vorher“

**Files:** keine Commits außer der Bilderliste.
- Create: `docs/world/valley-survey-2026-12.md` (Liste der Aufnahmepunkte und gefundenen Schwächen)

- [ ] **Step 1:** Worktree anlegen und Submodule nach dem lokalen Rezept initialisieren (`submodule.<path>.url` auf `H:/mmo/<path>`, `git -c protocol.file.allow=always submodule update --reference ...`). `data/client` und `data/editor` stehen auf den Commits, die `develop` aufzeichnet.
- [ ] **Step 2:** `mmo_edit`, `login_server`, `realm_server`, `world_server`, `e2e_client` bauen (Debug für E2E, Release für `mmo_edit`); `bin/Release/config` aus H:/mmo kopieren und auf die Daten des Worktrees zeigen.
- [ ] **Step 3:** Nächste freie IDs ermitteln (quests, units, objects, object displays, items, gossip, conditions, triggers, area triggers, cutscenes, loot) und als Tabelle oben in `docs/world/valley-survey-2026-12.md` festhalten. Alle späteren Tasks nehmen ihre IDs aus dieser Tabelle.
- [ ] **Step 4:** Bilderserie mit `mmo_edit --capture-view Worlds/Development/Development.hwld` (`--size 1920x1080 --grass --fog --warmup 240 --far-radius 4`) an diesen Punkten, je Mittag (0.5) und Dämmerung (0.8), nach `artifacts/valley_survey/before/`: Briarwatch-Lager (−60, 520), Flussauen (−320, 630), Waldwege (−260, 790), Backwater (−220, 930), Barrow-Ridge-Pfad (−180, 1000), Alte Steinbrücke (−474, 370), Crossroads Inn (−571, 452), Old Tams Häuschen (−591, 700), Wainbrook (−712, 562), Kingsroad-Wegstation (−262, 405), verfallener Wachturm, Barrowfield (−475, 230). Kamera auf Augenhöhe (Spielersicht), Blick in Laufrichtung.
- [ ] **Step 5:** Pro Bild die sichtbaren Schwächen in `docs/world/valley-survey-2026-12.md` notieren (leere Flächen, Wiederholungen, Übergänge, Licht, fehlende Szenen). Das ist die Eingabe für Task 4 und für Plan 3.
- [ ] **Step 6:** Commit `docs(world): valley survey before the south path`.

### Task 2: Atlas und Bible

**Files:**
- Modify: `data/world/atlas/map_0.json`
- Modify: `docs/world/bible.md` (neuer Abschnitt „Das Tal: Regionskonzept“, Verweis auf die Spec)
- Test: `python tools/world/lint.py --map 0`

**Interfaces:**
- Produces: Atlas-IDs `east_ferry_landing`, `charcoal_clearing`, `hunters_lodge`, `backwater_fishers`, `backwater_herbwife`, `old_stone_ring` (alle `placeholder`), Notizen `vista_watchtower`, `vista_backwater`, `vista_thornhand`, `event_woodcart`, `event_market_day`, `event_lamps`, `event_barrow_song` (alle `note`). Spätere Tasks referenzieren diese IDs.

- [ ] **Step 1:** Orte mit Radius und Art im Atlas anlegen; Lage auf begehbarem Grund wählen (`python -m worldkit query --map 0 --at X Z`), der Anleger direkt gegenüber Old Tams Häuschen (~(−591, 700)), der Steinkreis am Barrow-Ridge-Pfad (~(−180, 1000)).
- [ ] **Step 2:** Die Erkundungsstellen aus Spec-Abschnitt 8 als `note` mit dem Text „reserviert: begehbar und Sichtachse frei halten“.
- [ ] **Step 3:** Bible: die Entscheidungen aus Spec-Abschnitt 10 als [E] mit Datum 2026-12-08, die neuen Orte als [?] bis zur Bestätigung durch den Nutzer.
- [ ] **Step 4:** `lint.py --map 0` zeigt keine neuen Fehler; `render_map.py --bbox -800 300 100 1100` nach `generated/world/review/valley-south-path/atlas.png`.
- [ ] **Step 5:** Commit.

### Task 3: Die Fähre

**Files:**
- Data: zwei NPCs (Old Tam Carrow bleibt am Westufer; neu am Ostufer sein Enkel als Fährknecht), je ein Gossip-Menü mit Option „Übersetzen“ (`action_type` 4 = Trigger), zwei Trigger (je `PlayCutscene` 42 + `Teleport` 22), eine kurze Kamerafahrt über den Fluss je Richtung (siehe `docs/cutscenes.md`), eine Bedingung „nicht im Kampf, lebendig“.
- Test: `e2e/scenarios/valley_ferry.lua`

**Interfaces:**
- Consumes: Atlas `east_ferry_landing` (Task 2), Old Tams Häuschen ~(−591, 700).
- Produces: Gossip-IDs und Trigger-IDs der Fähre (in der Survey-Tabelle nachtragen); Ankunftspunkte West ~(−600, 705) und Ost am Anleger.

- [ ] **Step 1: Failing E2E** `valley_ferry.lua`: Spieler am Ostanleger wählt „Übersetzen“, steht danach innerhalb von 10 m vom Westankunftspunkt; zurück genauso; im Kampf (Ziel-Dummy angreifen) ist die Option nicht wählbar oder verweigert mit Meldung; als Geist ebenso; ein zweiter Spieler in der Gruppe bleibt am Ufer stehen.
- [ ] **Step 2:** Lauf: `powershell -File tools/e2e/e2e_run.ps1 -Scenario valley_ferry` → FAIL (NPC fehlt).
- [ ] **Step 3:** NPCs, Gossip, Bedingung, Trigger und Kamerafahrten anlegen (Skill `mmo-npc-designer`; Gossip-Optionen nur im Wurzelmenü, Untermenü-Optionen lehnt der Server ab). Reihenfolge im Trigger: zuerst `Teleport`, dann `PlayCutscene`, damit ein Abbruch den Spieler am Ziel lässt. Wenn `PlayCutscene` nach einem Teleport nicht sauber startet, Kamerafahrt weglassen und das dem Nutzer melden; der Teleport allein erfüllt die Spec.
- [ ] **Step 4:** Abbruch prüfen: Client während der Kamerafahrt beenden, neu einloggen → Spieler steht am Zielufer. Im Szenario als eigener Fall (`Reconnect`).
- [ ] **Step 5:** Lauf → PASS. Commit (Haupt-Repo + Daten-Submodule).

### Task 4: Die Orte am Waldufer

**Files:**
- Data: Dressing-Pässe in `data/world/passes/` über `tools/world/dress.py`; neue Gebäude/Props nur aus dem Asset-Katalog auf `develop`.
- Review: `generated/world/review/valley-south-path/places/`

**Interfaces:**
- Consumes: Atlas-Orte aus Task 2, Schwächenliste aus Task 1.
- Produces: bewohnbare Orte mit Platz für NPCs (Anker-Koordinaten je Ort in der Survey-Datei).

- [ ] **Step 1:** Pro Ort eine Szene entwerfen, die eine Geschichte zeigt (Köhlerplatz mit Meiler und Holzstapeln, Jagdhütte mit Trockengestell, Fischersteg am Backwater, Kräuterhütte, Anleger mit Boot und Glocke, Steinkreis halb im Farn). Skill `world-dresser`, `plan --anchor` auf ebenem Grund, `check`, `apply --skip-nav`.
- [ ] **Step 2:** Zwischen den Orten kleine Szenen ohne Quest entlang der Wege, so dass auf dem Weg Briarwatch → Waldwege → Backwater → Auen → Anleger etwa alle 150 m etwas zu sehen ist (z. B. Holzfuhre mit Achsbruch, Angler, Weidezaun mit Hirtin).
- [ ] **Step 3:** Erkundungsstelle `vista_backwater` begehbar und mit freier Sicht nach Süden halten.
- [ ] **Step 4:** Ein `check --nav` über alle Pässe; Schutzrouten aus `tools/world/nav_routes.json` bleiben begehbar; `prop_lint.py --map 0` ohne neue Fehler.
- [ ] **Step 5:** Aufnahmen „nachher“ an denselben Punkten wie Task 1 plus je Ort eine Nahaufnahme, Mittag und Dämmerung, nach `artifacts/valley_survey/after/`.
- [ ] **Step 6: Abnahme durch den Nutzer.** Bilder vorher/nachher zeigen; erst nach seinem OK weiter. Seine Anmerkungen einarbeiten und erneut aufnehmen.
- [ ] **Step 7:** Commit.

### Task 5: Menschen und Kreaturen am Südweg

**Files:**
- Data: NPCs (Köhler, Jäger, Fischer, Kräuterfrau, Hirtin, zwei Holzfäller), Kreaturen Level 5–7 (Wildschweine, Wölfe, Wilderer am Backwater, Schwarzdorn-Holzdiebe mit roter Armbinde), Spawns, Loot.
- Test: `python tools/world/report.py --map 0`

**Interfaces:**
- Consumes: Anker aus Task 4.
- Produces: Unit-IDs und Spawn-Gruppen, die Task 6 als Questziele nutzt.

- [ ] **Step 1:** NPCs mit Namen, kurzer Biografie und Tagesablauf anlegen (Skill `mmo-npc-designer`); jede Figur hat einen kleinen Alltagswunsch, aus dem eine Quest werden kann.
- [ ] **Step 2:** Kreaturen und Spawns; Fraktionen so setzen, dass Wildtiere die NPCs nicht angreifen (Falle aus der Haven-Straße: Feinde greifen fremde NPC-Fraktionen an). Questziele, die Beschwörungen wären, als inaktive Spawns mit `SetSpawnState`.
- [ ] **Step 3:** `report.py` zeigt die Südweg-Orte mit Spawns im Band 5–7 und keine neuen Fehler.
- [ ] **Step 4:** Commit.

### Task 6: Quests am Südweg (Level 5 → 7)

**Files:**
- Data: Quests, Questgegenstände, Objekte, Trigger.
- Create: `tools/tests/test_valley_south_data.py`
- Doc: `docs/valley-south-path.md` (Questliste mit IDs, Kette, Orte)

**Interfaces:**
- Consumes: Units/Spawns aus Task 5, Fähre aus Task 3.
- Produces: Quest-IDs des Südwegs; die letzte Quest führt zur Fähre.

- [ ] **Step 1: Failing guard test** `test_valley_south_data.py` liest die Questdaten und prüft für jede Südweg-Quest: hat Abgabe-NPC; `rewardxp > 0` und `rewardclassxp > 0`; keine Belohnung und kein Sammelobjekt mit Qualität grau; Texte in allen Locales; höchstens 50 % der Quests sind reine Kill-/Collect-Quests; keine Voraussetzung auf eine Nordweg-Quest (q25–q30, q39, q41–q47, q54, q55, q78, q79); die Summe aus Quest-XP plus erwarteter Kill-XP reicht von Level 5 bis Level 7 (aus der XP-Tabelle der Daten berechnet).
- [ ] **Step 2:** `python -m unittest tools.tests.test_valley_south_data -v` → FAIL.
- [ ] **Step 3:** Quests schreiben (Skill `mmo-quest-creator`, World-aware-Schritte): ein Einstieg in Briarwatch, der in den Wald schickt; Aufgaben aus dem Alltag der Figuren aus Task 5 mit wechselnden Mechaniken (Gespräch, Geleit, Objekt benutzen, Verteidigung, kleines Suchen); zwei Quests mit frühen Schwarzdorn-Spuren (rote Armbinde, gestohlenes Holz); ein leiser Hinweis am Steinkreis, der nichts auflöst; die letzte Quest schickt zum Anleger und zu Old Tam. Texte deutsch mit Ihr/Euch.
- [ ] **Step 4:** Test → PASS; `report.py` ohne neue `source_far`-Funde für die neuen Quests.
- [ ] **Step 5:** Commit.

### Task 7: Zweiter Eingang ins Westufer

**Files:**
- Data: eine Einstiegsquest bei Old Tam am Westanleger, die zu den Wainbrooks führt; Anpassung von Voraussetzungen der Haven-Straßen-Quests, wo nötig.
- Modify: `tools/tests/test_haven_road_data.py` (oder eigener Test in `test_valley_south_data.py`)

**Interfaces:**
- Consumes: Fähre (Task 3), letzte Südweg-Quest (Task 6).

- [ ] **Step 1: Failing test:** Für jede Quest aus q79–q92 gibt es einen Weg von „Südweg abgeschlossen, q78 nie angenommen“ zur Annahme, außer für q79 und q81, die an der Crossroads Inn bleiben dürfen; und ein Charakter mit q80 in Arbeit kann q80 an den Wainbrooks abgeben, egal von welcher Seite er kam.
- [ ] **Step 2:** Test → FAIL.
- [ ] **Step 3:** Einstiegsquest anlegen; Voraussetzungen nur lockern, nie neue harte Abhängigkeiten auf den Nordweg schaffen. Bestehende Questtexte, die „von der Crossroads Inn kommend“ voraussetzen, so anpassen, dass sie von beiden Seiten stimmen.
- [ ] **Step 4:** Test → PASS. Commit.

### Task 8: Durchspielen und Gate

**Files:**
- Create: `e2e/scenarios/valley_south_path.lua`

- [ ] **Step 1:** E2E: Charakter Level 5 in Briarwatch nimmt den Einstieg an, erledigt die Kette mit den Szenario-Helfern (`SelectGossipOption`, `UseItem`, `CastSpellOnObject(39, g)` für Objekte, vorher nahe Feinde töten), setzt über und nimmt die Westufer-Einstiegsquest an. Erwartet: Level ≥ 7 am Ende, alle Quests abgegeben.
- [ ] **Step 2:** `powershell -File tools/e2e/e2e_run.ps1` → alle Szenarien grün (erstes Szenario nach dem Hochfahren kann „World join failed“ melden: erneut laufen lassen).
- [ ] **Step 3:** Review-Paket `generated/world/review/valley-south-path/` mit Karte vorher/nachher (`render_map.py --dump-state` / `--diff`), Bildern aus Task 4 und Questliste.
- [ ] **Step 4:** `/gate full` grün; dann dem Nutzer das Review-Paket geben und auf seine Freigabe für `/ship` warten.
