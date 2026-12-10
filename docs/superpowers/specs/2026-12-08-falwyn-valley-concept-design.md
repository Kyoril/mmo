# Das Tal zwischen Oakenshire und Haven — Regionskonzept „Die Welt öffnet sich“

Stand 2026-12-08. Entstanden im Gespräch mit dem Nutzer (Brainstorming). Dies ist ein **Inhalts- und
Weltkonzept**, kein Code-Design. Es ist das erste von mehreren Projekten (siehe Abschnitt 12).

## 1. Warum

Das Leveln bis 10 funktioniert, fühlt sich aber roh an. Oakenshire ist liebevoll gebaut; danach fällt
die Qualität stark ab. Der Nutzer beschreibt das Gebiet nach Oakenshire so: *„weniger liebevoll
platziert, sehr weitläufig mit relativ langweiligen generischen Inhalten, wenn überhaupt Inhalte da
sind, visuell viele Schwachstellen, und es fehlt ein durchdachtes Konzept für diesen Teil der Welt.“*

Die Bestandsaufnahme (Abschnitt 9) bestätigt das: Für Oakenshire gab es eine Skizze mit klarer Gestalt
(geborgenes Tal im Bergring); für das Tal dahinter gibt es nur eine Liste von Gegnergebieten. Die
Inhalte klumpen im Nordwesten, der Süden und Osten des Tals sind leer.

Vorbild für das Erleben ist Guild Wars 2: Die Welt selbst ist der Inhalt, man stolpert beim Laufen über
Dinge, Aussichtspunkte zeigen die Landschaft, Sprungrätsel belohnen Neugier.

## 2. Die Idee

**Die Welt öffnet sich.** Die ersten zehn Level sind ein Bogen in drei Schritten, mit jedem Schritt wird
die Welt größer:

1. **Geborgen** — Oakenshire, das Tal im Bergring mit nur einem Tor (Level 1–5, unverändert).
2. **Die Welt öffnet sich** — ein lebendiges, grünes Flusstal, die Lebensader, die Haven versorgt
   (Level 4–10).
3. **Zivilisation** — Haven, die erste große Stadt am Hafen (Level 10). Der Hollow Choir (Level 10)
   liegt unter der Abtei auf dem Plateau nördlich von Briarwatch und ist der Abschluss des
   Gräber-Fadens (6.6).

Was ein Spieler danach erzählen soll:

> „Nach Oakenshire geht's raus ins grüne Flusstal: überall Leben, Höfe, das Gasthaus an der Brücke.
> Am Rand stehen diese alten Gräber und die Abtei, über die alle nur flüstern. Und am Ende kommt Haven,
> die erste große Stadt am Hafen.“

**Ton:** einladend, hell, alltäglich. Die Gefahren sind örtlich und gewöhnlich (Wölfe an der Weide,
Banditen an der Straße, ein Keiler im Rübenfeld). **Kein kaputtes Land, das zurückerobert werden muss**
— der Nutzer hat das für den Spielanfang ausdrücklich verworfen („wirkt eher wie eine
Endgame-Gebietsbeschreibung“). Die Idee „verlorene Mark“ ist für ein späteres, gefährlicheres Gebiet
aufgehoben (der Osten, laut Skizze „wilder, gefährlicher“).

**Das Geheimnis bleibt am Rand:** Hügelgräber und die Abtei mit dem Glockenturm sieht man von weitem,
die Leute im Tal reden leise darüber. Das macht neugierig, ohne das Tal düster zu machen.

## 3. Ziele, Nicht-Ziele, Anti-Ziele

**Ziele**
- Ein roter Faden von Oakenshires Westtor bis Haven, den ein Spieler nacherzählen kann.
- Dichte statt Leere: auf dem Hauptweg alle ~150 m etwas Sehenswertes oder etwas zu tun.
- Jeder Ort hat Menschen mit kleinen Geschichten; Quests entstehen aus deren Alltag.
- Abwechslungsreiche Aufgaben: höchstens etwa die Hälfte der Quests eines Abschnitts sind reines
  „töte X“ / „sammle X“.
- Visuell auf Oakenshire-Niveau.
- Stellen für Aussichtspunkte, Sprungrätsel und Events sind im Konzept gesetzt, damit die späteren
  Erkundungs-Systeme einen Platz haben.

**Nicht-Ziele (in diesem Projekt)**
- Die Erkundungs-Systeme selbst (Aussichtspunkte, Zonen-Fortschritt, Sprungrätsel-Truhen,
  Event-Ablauf). Eigenes Projekt.
- Vorfreude-Systeme (Spell-Vorschau, Meisterungen, Loot). Eigenes Projekt.
- Oakenshire, Haven-Stadt und der Hollow Choir selbst.
- Die Nord-Erweiterung (Bergsee/Magierturm am Ende der Northroad, `feature/falwyn-expansion`) und der Osten.

**Anti-Ziele (wäre ein Fehlschlag, auch wenn es technisch funktioniert)**
- Ein düsteres, zerstörtes Gebiet direkt am Anfang.
- Verteilte Gegnergruppen mit Questgeber dazwischen („Töte 8 Wölfe“-Ketten).
- Weite Flächen ohne Inhalt; Quest-Wege über 250 m vom Questgeber.
- Bunte Asset-Haufen statt gezielt gesetzter Szenen (Geschmack des Nutzers).
- Nacktes Gelände ohne Dekoration als „fertig“ (Urteil des Nutzers zur Nord-Erweiterung: nur mit
  Kit-Assets dekorierte Ansichten sind der Maßstab).

## 4. Rahmenbedingungen

- World Bible `docs/world/bible.md` gilt: Ton „praktisch, trocken, menschlich“, stilisiert und
  handgemalt, Inspiration klassische MMOs. Nur der Nutzer erhebt etwas zu [E].
- **Norden ist −Z**, Osten +X. Richtungswörter in Questtexten gegen die Karte prüfen.
- Jede Quest endet mit einer Abgabe; jede Quest setzt `rewardclassxp`; Quest-Belohnungen und
  Sammelobjekte sind nie graue Gegenstände.
- Deutsche Texte: Ihr/Euch/Euer.
- Höhlen und geschlossene Orte werden als WMO gebaut.
- Der Nutzer darf Straßen, Atlas-Orte und ihre Spawns verschieben, um dem Green-Valley-Konzept zu folgen
  (Bible 3.5, [E]).
- Kanon, der bleibt: der Schwarzdorn-Plot (rote Armbinden → Brückenzoll → Hofaufkäufe → Kerzenmacher
  Ambrose Tallow, q24/q79/q84–q92), Barrow-King Morthas und das Barrowfield (q48–q53), der Hollow Choir
  unter der Abtei (q57–q62), Haven und seine Bewohner.
- Abhängigkeiten: Die Klassen-Freischaltquests q35 (Cleric), q37 (Acolyte) und q39 (Scout) schicken
  Spieler zu Gegnern in Briarwatch und an der Königsstraße; sie müssen auf die neuen Gegner und Orte
  umgestellt werden.
- Werkzeuge: worldkit, Atlas `data/world/atlas/map_0.json`, `render_map.py`, `report.py`, Dressing-Pässe
  und die Quest-/NPC-Skills mit ihren World-aware-Schritten (`tools/world/README.md`).

## 5. Ansätze

Betrachtet wurden drei Wege durchs Tal:

- **A) Zwei Ufer** — Oakenshire → Waldufer im Osten → Alte Steinbrücke/Crossroads Inn als Schwelle →
  Bauernufer im Westen (Haven-Straße) → Haven; das Barrowfield als unheimliche Nebenregion am Nordrand.
  Natürliche Erzählung durch den Fluss, füllt das leere Gelände, behält die guten Teile. Eher linear.
- **B) Kreuzung als Drehscheibe** — früh zur Crossroads Inn, von dort in drei Richtungen. Mehr Freiheit,
  aber die Inn liegt jenseits des Flusses, der Weg dorthin bliebe leer, und das schrittweise Öffnen der
  Welt ginge verloren.
- **C) Quests nur an der Straße, der Rest offene Wildnis** — Guild Wars 2 in Reinform, aber ohne die noch
  fehlenden Erkundungs-Systeme bliebe die Wildnis leer.

**Gewählt (Nutzer): A, mit den Erkundungsstellen aus C** — Wald und Fluss bekommen im Konzept die Stellen
für Aussichtspunkte, ein Sprungrätsel und Events; gebaut werden sie mit den Systemen.

Für die Anbindung des Waldufers wurden danach erwogen: eine Schleife am Fluss zurück zur Brücke
(einfach, ein Weg), eine Fähre bei Old Tam als zweite Querung (zwei Wege, mehr Freiheit, mehr Inhalt
nötig) und eine Verlegung der Hauptstraße durch den Wald (großer Geländeumbau). **Gewählt (Nutzer): die
Fähre bei Old Tam.**

## 6. Die Region

```
                     Barrowfield (Rand, 8–10) ──► zurück zur Abtei über Briarwatch / Hollow Choir (10)
                          ▲
                ┌──► Königsstraße, Wegstation ──► Alte Steinbrücke, Crossroads Inn ──┐
                │     (Nordweg, 5–7)                                                  ▼
 Oakenshire ──► Briarwatch                                                   Westufer, Höfe ──► Haven
   1–5          4–6                                                           7–10              10
                │                                                                     ▲
                └──► Waldufer, Backwater ──► Flussauen ──► Fähre bei Old Tam ─────────┘
                      (Südweg, 5–7)
```

**Zwei Wege ins Westufer (Entscheidung des Nutzers):** Von Briarwatch führen zwei gleichwertige Wege
über den Fluss — im Norden die Königsstraße mit Wegstation, Wachturm, Alter Steinbrücke und Crossroads
Inn; im Süden der Wald, das Backwater und die Flussauen, wo Old Tam Carrow (heute Fährmann der
Haven-Straße, Häuschen ~(−591, 700)) übersetzt. Beide Wege enden mit Level ~7 am Westufer.

- **Jeder Weg muss für sich allein** genug Inhalt für Level 5 → 7 tragen; ein Spieler kann den anderen
  Weg später nachholen (dann leicht unter seinem Level, aber nicht trivial).
- **Das Westufer braucht zwei Eingänge:** Wer über die Brücke kommt, startet an der Crossroads Inn
  (q78 → q79/q80/q81, wie heute); wer mit der Fähre kommt, landet bei Old Tam und den Höfen und braucht
  dort einen eigenen Einstieg in dieselbe Kette (z. B. bei den Wainbrooks). Die Haven-Straßen-Quests
  werden so geordnet, dass sie von beiden Seiten aus funktionieren.
- **Die Fähre:** Old Tam wird früher eingeführt (als Fährmann auf dem Südweg) und bleibt später der
  Beobachter der Schmugglerboote (q87/q88). Wie die Überfahrt technisch umgesetzt wird (Gespräch mit
  kurzer Kamerafahrt über das Cutscene-System, ein fahrendes Boot o. Ä.), entscheidet der Bauende; sie
  muss in beide Richtungen gehen.
- Die Flussauen ~(−320, 630) liegen dem Fährhäuschen gegenüber; dort entsteht der Anleger am Ostufer.

Koordinaten sind Richtwerte aus der heutigen Karte (x, z; Norden −Z).

### 6.1 Briarwatch — das Dorf am Waldrand (Level 4–6), ~(−60, 520)

- **Heute:** Thalrics Arbeitslager, erzählt als „Mark, die zurückerobert wird“.
- **Neu:** ein junges, wachsendes Dorf am Waldrand vor Oakenshires Tor. Man baut, sägt, handelt —
  Aufbruchstimmung statt Belagerung. Hier lernt der Spieler, dass hinter dem Tor die Welt weitergeht.
- **Menschen** (bleiben, mit neuen Aufgaben): Thalric Stonehammer (Baumeister), Quartiermeister Harlan
  Pike, Scout Mirelle Voss, Hearthkeeper Maida Thorn (Seelenbinderin). Dazu neue Alltagsfiguren
  (z. B. Holzfäller, eine Hirtin mit Weide am Dorfrand).
- **Ärger:** Wölfe an der Weide; erste Anzeichen des Schwarzdorns (Holzfäller werden bedrängt, Werkzeug
  verschwindet) — die rote Armbinde aus Oakenshires Wald taucht wieder auf.
- **Erkundung (C):** Aussicht vom Dorfrand auf das Tal ist ein natürlicher erster Blick (kein
  Aussichtspunkt nötig, aber die Sichtachse zum Fluss freihalten).

### 6.2 Das Waldufer und das Backwater (Level 5–7), ~(−330..−60, 600..1000)

Das heute leere Gelände aus dem Green-Valley-Konzept: Flussauen (~(−320, 630)), Waldwege
(~(−260, 790)), der Backwater-Teich (~(−220, 930)), der Hang zum Bergring im Osten.

- **Leben:** Holzfäller und ein Köhlerplatz im Wald, eine Jagdhütte, Fischer und eine Kräuterfrau am
  Backwater, Weiden in den Flussauen. Jeder Ort mit ein, zwei Menschen und ihrer kleinen Geschichte.
- **Maren Duskvale** wird hier zur **Kartografin des Tals**: Sie vermisst das Land für Haven und
  ist später die natürliche Figur, die den Spieler an Aussichtspunkte und den Zonen-Fortschritt
  heranführt.
- **Ärger:** Wildschweine und Wölfe, Wilderer am Backwater (die Mirewater-Wilderer ziehen hierher),
  Schwarzdorn-Männer, die Holz und Fuhren stehlen.
- **Geheimnis am Rand:** ein alter Grabhügel oder Steinkreis am Barrow-Ridge-Pfad (~(−180, 1000)) als
  erster leiser Hinweis auf die Gräber — sichtbar, gemunkelt, nicht aufgelöst.
- **Erkundung (C):** ein Aussichtspunkt am Hang über dem Backwater mit Blick nach Süden auf Haven und
  den Hafen; ein Event „Holzfuhre nach Briarwatch“ (Fuhrwerk geleiten, Überfall abwehren).

### 6.3 Die Schwelle — Königsstraße, Alte Steinbrücke, Crossroads Inn (Level 5–7)

- **Kingsroad-Wegstation** ~(−262, 405), Wayfarer Captain Aldric Vane: bleibt als Ort; seine Aufgaben
  werden neu geschrieben (keine „Töte 10 Marodeure“).
- **Der verfallene Wachturm** an der Königsstraße: heute Banditennest (q27/q39). Neu: Die Banditen sind
  Schwarzdorn-Leute, die den Verkehr zur Brücke beobachten. Der Turm wird **Aussichtspunkt und
  Sprungrätsel** (Kletterweg durch die Ruine nach oben, Truhe oben, Blick über die Brücke und das Tal).
  In diesem Projekt wird der Kletterweg nur freigehalten (Abschnitt 8); gebaut wird er mit den
  Erkundungs-Systemen.
- **Alte Steinbrücke** und **Crossroads Inn** ~(−571, 452): Übergang „auf die zivile Seite des
  Flusses“ (q78). Bleiben, inklusive Brask und seinem falschen Zoll (q79).
- **Erkundung (C):** Event „Markttag an der Crossroads Inn“ (Händler, Fuhrleute, kleine Aufgaben).

### 6.4 Das Westufer — die Haven-Straße (Level 7–10)

Bleibt weitgehend wie es ist (q79–q92): Pip und die Straßenlaternen, die Wainbrooks, Witwe Thistledown
und Old Rootsnout, Old Tam der Fährmann, die Schmuggler an der Thornhand Landing, Gate Island, die
Auflösung des Schwarzdorn-Plots in Haven.

- **Erkundung (C):** Aussichtspunkt mit Blick auf Haven und den Hafen (z. B. die Anhöhe westlich der
  Thornhand Landing aus q87); Event „Laternen der Haven-Straße“ in der Dämmerung (q80 als
  wiederkehrendes Event denken); Old Rootsnout als umherziehender Elite-Gegner.

### 6.5 Der Rand — das Barrowfield (Level 8–10), ~(−475, 230)

Bleibt als geschlossener Bogen (q48–q53, q56, q93, q94) und ist das „Geheimnis am Rand“, das zum
Hollow Choir führt.

- Das bisherige **Mirewater-Moor** nordwestlich der Straße wird Teil des Gräberlands: die alten
  Dammwege der Arbeiter, die heute als Untote umgehen (q49). Die Mirewater-Quests q42–q47 entfallen.
- Ein neuer Einstieg ersetzt q48 (heute von Maren aus dem Mirewater).
- **Erkundung (C):** Event „Der Gesang“ — nachts singen die Gravespeakers, Tote steigen auf.

### 6.6 Die zwei Fäden

- **Der Schwarzdorn (Alltagskriminalität, aufgelöst mit Level 10):** rote Armbinden in Oakenshires Wald
  (vorhanden) → Ärger bei Holzfällern in Briarwatch und am Waldufer (neu) → Beobachter im Wachturm (neu)
  → Brasks Zoll an der Brücke → Hofaufkäufe und Feldspuk bei den Wainbrooks → der Kerzenmacher in Haven
  (vorhanden). Die neuen Abschnitte legen frühe Spuren, die Haven-Straße löst auf.
- **Der Gesang unter den Gräbern (altes Geheimnis, angeteasert):** Der Glockenturm der Abtei
  (atlas `dungeon_entrance`, (103, 346), bleibt dort) steht auf dem Plateau über Briarwatch und ist von
  Anfang an sichtbar; der Pfad hinauf ist überwachsen und unauffällig, die Leute im Dorf reden ungern
  darüber. Steinkreis/Grabhügel am Waldufer (neu, leise) → Barrowfield und Morthas → verstimmte Steine
  (q93) → zurück zur Abtei über Briarwatch und in den Hollow Choir (q57). Der Faden schließt sich also
  dort, wo der Spieler ihn zuerst gesehen hat, und führt über Level 10 hinaus.

## 7. Dichte- und Qualitätsregeln

- Auf dem Hauptweg etwa alle 150 m etwas: ein Ort mit Menschen, eine kleine Szene ohne Quest
  (Fuhrwerk mit Achsbruch, Angler am Steg, Kinder am Bach), ein Aussichtspunkt oder eine Begegnung.
- Jeder Abschnitt hat einen Mittelpunkt mit Menschen (Briarwatch, Wegstation, Crossroads Inn, Höfe,
  Barrowfront-Lager).
- Quest-Ziele höchstens ~250 m vom Questgeber (`report.py` meldet `source_far`).
- Abwechslung pro Abschnitt: Gespräch, Geleit, Benutzen von Objekten, kleine Rätsel, Verteidigung —
  die Haven-Straße ist das Vorbild.
- Visuell: vor dem Umbau eine Bilderserie jedes Ortes im echten Client aufnehmen (Rezept in
  `client-visual-verification`); Maßstab ist Oakenshire. Szenen gezielt setzen, keine Asset-Haufen.

## 8. Erkundungsstellen (für die späteren Systeme reserviert)

| Art | Ort | Abschnitt |
|---|---|---|
| Aussichtspunkt + Sprungrätsel | verfallener Wachturm an der Königsstraße | 6.3 |
| Aussichtspunkt | Hang über dem Backwater, Blick nach Süden auf Haven | 6.2 |
| Aussichtspunkt | Anhöhe westlich der Thornhand Landing, Blick auf Haven und Hafen | 6.4 |
| Event | Holzfuhre nach Briarwatch | 6.2 |
| Event | Markttag an der Crossroads Inn | 6.3 |
| Event | Laternen der Haven-Straße (Dämmerung) | 6.4 |
| Event | Der Gesang im Barrowfield (Nacht) | 6.5 |
| Umherziehender Elite-Gegner | Old Rootsnout | 6.4 |

Bis die Systeme existieren, werden diese Stellen als Atlas-Notizen gesetzt und beim Umbau freigehalten
(begehbar, Sichtachsen frei).

## 9. Bestandsaufnahme und was mit dem Bestand passiert

| Bestand | Urteil | Was passiert |
|---|---|---|
| q78–q92 Haven-Straße | stark: lebendig, abwechslungsreich, durchgehender Plot | bleibt; nur Anschluss nach vorne anpassen |
| q48–q53, q56, q93, q94 Barrowfield | gut: geschlossener Bogen mit Herz | bleibt; neuer Einstieg statt q48 |
| q25–q30, q41, q54, q55 Briarwatch | generisch („töte X“), erzählt Rückeroberung | ersetzt; Figuren Thalric, Pike, Voss bleiben |
| q42–q47 Mirewater | generisch | entfallen; Maren Duskvale zieht ans Waldufer, Wilderer ans Backwater |
| q35, q37, q39 Klassenquests | Abhängigkeit | auf neue Gegner/Orte umstellen |
| Süden/Osten des Tals (Auen, Waldwege, Backwater, Barrow Ridge) | leer | wird Abschnitt 6.2 |
| Inhalte klumpen im Nordwesten | Problem | Briarwatch-Inhalte wandern nach Süden ans Waldufer |

## 10. Entscheidungen des Nutzers

- Zuerst das Regionskonzept, dann Systeme und Umbau.
- Für den Anfang ein einladendes, lebendiges Gebiet, kein kaputtes Land.
- Bestand „neu denken“, mit Bestandsaufnahme vorweg (Ergebnis Abschnitt 9, bestätigt).
- Weg durchs Tal: Ansatz A (zwei Ufer) mit den Erkundungsstellen aus C.
- Das Waldufer wird nicht als Schleife, sondern als zweiter Weg angebunden: Fähre bei Old Tam von den
  Flussauen zum Westufer (Abschnitt 6).

### Festlegungen nach der Prüfung (vom Assistenten gesetzt, vom Nutzer korrigierbar)

- **Laufende Charaktere:** Ersetzte und entfallene Quests werden stillgelegt, ihre IDs nie
  wiederverwendet; alle neuen Quests bekommen neue IDs. Für q35/q37/q39 sorgt der Umbau dafür, dass
  Charaktere mitten in der Quest sie weiter abschließen können (alte Gegner bleiben bis zur Umstellung
  erreichbar, oder es gibt neue Quest-IDs mit derselben Freischaltung). Was über Nacht live geht, darf
  keinen Charakter von einer Klassen-Freischaltung aussperren.
- **Assets:** Gebaut wird mit dem, was auf `develop` liegt. Fehlt für einen Ort ein passendes Kit, ist
  dessen Import Teil des Umbau-Projekts und wird in dessen Plan als eigener Schritt eingeplant.
- **Abtei:** bleibt, wo sie ist (siehe 6.6).

## 11. Dem Bauenden überlassen

- Namen neuer Orte und Figuren, Anzahl und genaue Lage der Höfe/Hütten am Waldufer.
- Die konkreten neuen Quests für 6.1–6.3 und den neuen Barrowfield-Einstieg, im Rahmen von Abschnitt 6–7.
- Gegnerarten und Level im Detail, solange die Bänder aus Abschnitt 6 halten.
- Ob q27/q39-Gegner umbenannt oder neue Einheiten angelegt werden.
- Die genaue Lage der Erkundungsstellen innerhalb der genannten Orte.

## 12. Folgeprojekte

1. **Umbau des Tals** nach diesem Konzept (Gelände, Dekoration, NPCs, Quests, visuelle Schwächen).
2. **Erkundungs-Systeme** nach Guild-Wars-Vorbild: Aussichtspunkte (Kameraschwenk über das
   Cutscene-System), Zonen-Fortschritt auf der Weltkarte, Sprungrätsel mit Truhen, wiederkehrende Events.
3. **Vorfreude über das Level hinaus:** Spell- und Rang-Vorschau, Meisterungen (Gleiter als erste),
   begehrenswerter Loot.
