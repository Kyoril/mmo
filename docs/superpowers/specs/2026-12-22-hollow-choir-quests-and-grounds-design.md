# Hollow Choir: Questreihe, Abteigelände und das vierte Buch

Stand 2026-12-22, einmal gegengelesen und korrigiert. Vom Nutzer am 2026-12-22 freigegeben. Branch `feature/hollow-choir-quests`.

Kennzeichnung: **[N]** = vom Nutzer so gesagt, **[V]** = mein Vorschlag, **[G]** = in den Daten oder
im Editor gemessen.

## 1. Warum

Der Nutzer möchte den Dungeon Hollow Choir questtechnisch gut einbinden und die Landschaft davor
weiter verfeinern, bis sie „AAA Niveau“ hat. [N] Der Eingang wurde am 21.12. neu gebaut und mit NPCs
besetzt. [N] Außerdem soll der Dungeon Wiederspielwert bekommen: längere Questreihen, die man vorbereiten
muss, am Ende ein Schlüssel zu weiteren Teilen des Dungeons, eventuell mit optionalem Boss und neuer Beute
oder einem ganzen neuen Abschnitt. [N]

Die Questreihe ist dem Umbau nicht gefolgt:

- **Der Auftraggeber steht am falschen Ort.** Osric Dawnmere gibt q57–q62 im Barrowfront-Lager
  (−436, 262), rund 550 m vom Portal (140, 345). Für jede der drei Stufen läuft eine Gruppe hin und
  zurück. [G]
- **Zwei Geschichten wissen nichts voneinander.** Rook und Edwin (q122–q124) erzählen von Totenbüchern
  und Namen, Osric von Wächtern und Siegeln. Oswin ist zweimal Ziel (q58 und q124). [G]
- **q57 hat keine Vorbedingung**, sagt aber „Morthas ist gefallen“. Die Dailies q60–q62 sind ohne die
  Reihe zu haben. q57–q62 haben weder Zwischen- noch Abgabetext. [G]
- **Die neuen Untoten vor der Abtei** (Einheiten 222–224) kommen in keiner Quest vor. [G]
- **Nach dem ersten Durchgang gibt es wenig Neues:** drei Dailies und seltene Truhen. Dabei steht das
  Skriptorium neben der Eingangshalle (x −25…11, z 6…30) fertig eingerichtet, beleuchtet und ohne einen
  einzigen Gegner da, ebenso die Galerie über dem Kreuzgang. [G]
- **Scouts gehen leer aus.** q59 bietet einen Stoffgürtel und Kettenarmschienen. Im ganzen Spiel gibt
  es keinen seltenen Leder-Gegenstand. [G]

## 2. Ziele, Nicht-Ziele, Anti-Ziele

**Ziele**
- Ein Spieler kann die Geschichte in drei Sätzen nacherzählen (Abschnitt 5).
- Allein kommt man bis vor das Portal und hat dort etwas zu tun. Mit einer Gruppe nimmt man alle
  Bossquests auf einmal an und gibt sie nach einem Durchgang an derselben Stelle ab.
- Der Weg vom Westtor bis zum Portal sieht an jeder Stelle so gut aus wie der Westbogen heute.
- Wer den Dungeon geschafft hat, hat einen Grund für den zweiten, dritten und zehnten Besuch: eine Reihe,
  die Vorbereitung verlangt, eine Tür, die sich dadurch öffnet, und Beute, die es nur dort gibt.

**Nicht-Ziele**
- Die drei vorhandenen Bosskämpfe, ihre Beute und die vorhandenen Räume und Gegner.
- Neue Dungeon-Geometrie. Ein neuer Flügel ist ein eigenes, späteres Projekt (Abschnitt 7).
- Die Barrowfield-Reihe (q48–q53, q94) und Briallas Dailies (q63–q65).
- Neue Meshes oder Texturen, neue Sprachaufnahmen, Engine-Arbeit. Alles entsteht aus vorhandenen Teilen.

**Anti-Ziele**
- Westbogen, Hof und Portal verlieren nichts. Sie sind der stärkste Teil und bleiben, wie sie sind.
- Keine Findlinge (`SM_stone_06`) auf Felswänden, keine Rauchpuffer, keine glatten Terrainwände.
- Keine Pflichtlaufwege zurück ins Barrowfront-Lager.
- Die Frage, wer die Treppe unter dem Chor geschlagen hat, bleibt offen. Kein Text beantwortet sie.

## 3. Rahmen

- Quests: `rewardxp` und `rewardclassxp` gesetzt, Abgabe immer bei einem NPC, nie AutoRewarded, höchstens
  vier Zähler, Belohnungen nie grau. Texte nach dem Quest-Leitfaden in `docs/world/bible.md` (nüchtern,
  kurze Sätze, trockener Humor), Deutsch mit Ihr/Euch. Alle vier Sprachen.
- `data/client` und `data/editor` sind Submodule. `data/client/ClientDB/*.data` muss der Editor-Kopie
  entsprechen (`tools/tests/test_clientdb_mirror.py`).
- Gearbeitet wird nur im Worktree `H:/mmo-hollow-choir`. `H:/mmo` hat offene Änderungen des Nutzers und
  laufende Programme. Der Worktree hat keinen Build; für Aufnahmen läuft `H:/mmo/bin/Release/mmo_edit.exe`
  mit Arbeitsordner im Worktree.
- Freie Ids laut `H:/mmo` (mit den offenen Gegenständen des Nutzers): Quest 125, Einheit 225, Objekt 52,
  Gegenstand 277, Trigger 222. Dieser Entwurf plant Quests 125–134, Einheiten 225–226, Objekte 52–59 (Lampen, Steinring, Tür,
  Schloss, Buch), Gegenstände 277 und 281–290. Vor dem Schreiben erneut prüfen und bei Kollision verschieben.
- Kein Push. Landen über `/ship` erst nach Freigabe durch den Nutzer.

## 4. Wege, die zur Wahl standen

1. **Edwin als Zentrum (gewählt [N]).** Rook und Osric schicken beide zu Edwin am Westbogen. Er trägt
   die ganze Reihe. Kurze Wege und eine Geschichte; Osric verliert seine Dungeonquests.
2. **Osric behalten.** Wenig Datenarbeit, aber die langen Wege und zwei parallele Geschichten bleiben.
3. **Zusätzlich eine Geschichte im Dungeon** mit Objekten und einem NPC auf Karte 1. Am reichsten, aber
   am größten, und sie greift in fertige Bossabläufe ein.

Der Nutzer hat am 22.12. „Edwin als Zentrum“ gewählt und danach den Wunsch nach Schlüssel und weiteren
Teilen des Dungeons ergänzt. Dafür stehen in Abschnitt 7 eigene Wege zur Wahl.

**Reihenfolge und Landung [V]:** Drei Teile, die nacheinander fertig werden und einzeln landen können:
**Teil 1** Questreihe und Gegner vor der Abtei (Abschnitte 6 und 8), **Teil 2** Landschaft (Abschnitt 9),
**Teil 3** das vierte Buch (Abschnitt 7). Teil 3 braucht Teil 1, Teil 2 ist unabhängig.

## 5. Die Geschichte [V]

Die Brüder sangen bei jeder Beisetzung den Namen des Toten ein einziges Mal. Jetzt singen sie sie
wieder, und was gesungen wird, steht auf. **Oswin schreibt die Namen auf, Mereth beklagt sie, Veyr singt
sie.** Edwin, der Küster, hat alle drei selbst begraben und findet seinen eigenen Namen im Buch.

Das passt zu den vorhandenen Bosstexten („A voice is missing from my choir“) und zu q123/q124. Der rote
Faden ist neu und kommt als Stand [C] in die Bibel, sobald er in den Daten ist.

## 6. Questfolge

```
Rook 122 ──┐
Osric 133 ─┴─> Edwin 123 ──┬─> 125  allein   Oathbound Remains
 (beide freiwillig)        ├─> 126  allein   vier Grablampen
                           ├─> 124  Gruppe   Oswin
                           ├─> 134  Gruppe   Mereth
                           └─> 59   Gruppe   Veyr, Auswahl ──┬─> 127 zu Osric
                                                             └─> 60, 61, 62 täglich
```

Nach q123 (rund fünf Minuten, allein) liegen alle fünf Aufträge gleichzeitig bei Edwin. Die
Solo-Aufträge sperren die Gruppenaufträge nicht, damit niemand seine Gruppe warten lässt.

| Id | Titel (de / en) | Von → bis | Ziel | Stufe, Vorquest | EP = Klassen-EP, Kupfer |
|---|---|---|---|---|---|
| 122 | unverändert | Rook → Edwin | hingehen | 9, – | 230, 60 |
| 133 neu | Die Weise aus den Hügeln / The Tune from the Mounds | Osric → Edwin | hingehen | 10, 53 | 230, 60 |
| 123 | unverändert | Edwin | drei Totenbücher | 9, – | 650, 210 |
| 125 neu | Mit dem Gesicht zur Tür / Facing the Door | Edwin | 8 Oathbound Remains (222) | 9, 123 | 700, 230 |
| 126 neu | Vier Lampen / Four Lamps | Edwin | vier Grablampen anzünden | 9, 123 | 650, 210 |
| 124 | unverändert | Edwin | Oswin (86) | 10, 123 | 950, 720 |
| 134 neu | Die Klage unter dem Kreuzgang / The Lament Beneath the Cloister | Edwin | Mereth (87) | 10, 123 | 1000, 1000 |
| 59 | Bringt den Kantor zum Schweigen / Silence the Cantor | Edwin | Veyr (88) | 10, 123 | 1500, 3000, Auswahl |
| 127 neu | Nachricht ans Hügelgräberfeld / Word to the Barrowfront | Edwin → Osric | hingehen | 10, 133 und 59 | 230, 100 |
| 57, 58 | auslaufend | niemand mehr → Osric | unverändert | – | wie bisher |
| 60, 61, 62 | täglich, Titel unverändert | Edwin | wie bisher | 10, 59 | wie bisher |

- **Auswahl bei q59:** Choirbinder's Sash (153, Stoff), Reliquary Bracers (154, Kette) und neu
  **Sexton's Gloves / Handschuhe des Küsters** (277, Leder, Hände, selten, Stufe 10, Gegenstandsstufe 14,
  Macht 2, Finesse 1, Zähigkeit 2, Rüstung nach der Reihe der vorhandenen Lederteile, etwa 50). Reihenfolge
  153, 154, 277, damit die Auswahlindizes gleich bleiben.
- **`suggestedplayers` 5** für 124, 134, 59 und die drei Dailies.
- **Osric** behält q49, q50, q53, q94, gibt q133 und beendet q127, dazu q57 und q58 für alle, die sie noch im Buch haben.
- **Keine Verkettung 133 → 122 oder umgekehrt.** Wer beide Hinweise hat, gibt beide bei Edwin ab.
- **q127 braucht q133 und q59** (geändert nach der Prüfung am 22.12.): Die Nachricht bringt Osrics Blatt zurück.
  Wer über Rook kam, hatte es nie. Umsetzung: `prevquestid` 133 und `nextquestid` 127 an q59.

### Folgen für laufende Charaktere

- **q57 und q58 werden nicht umgebaut, sondern laufen aus.** Der Queststand wird beim Laden nicht neu
  geprüft; geänderte Ziele würden Charaktere mit diesen Quests im Buch dauerhaft festsetzen. [G] Deshalb
  bleiben Ziele, Belohnung und Abgabe bei Osric, nur annehmen kann man sie nicht mehr. Die neuen Fassungen
  bekommen eigene Ids (133, 134).
- Wer q57–q59 schon belohnt bekam, kann q133 und q134 trotzdem machen (zusammen 1230 EP und 1060 Kupfer),
  dazu q123–q127, und behält die Dailies. Das nehme ich in Kauf.
- q59 behält Ziel und Auswahlindizes; nur Geber, Abgabe, Vorquest und Text ändern sich. Wer sie im Buch
  hat, gibt sie bei Edwin ab.
- Wer die Dailies ohne q59 gemacht hat, muss q59 erst abschließen.

### Texte (deutsche Fassung zur Freigabe)

Englisch ist die Grundfassung und wird mit demselben Inhalt geschrieben, Französisch und Russisch folgen
bei der Umsetzung. N = Name des Spielers (`$N`).

**133** – *Auftrag:* „Morthas ist gefallen, doch das Geflüster hat nur die Richtung gewechselt. Es kommt
jetzt aus dem Osten, von der alten Abtei über Oakenshires Westtor. // Die Grabredner summten immer
dieselbe Weise. Ich habe sie aufgeschrieben, so gut ich konnte. Bringt sie Edwin Ashcombe, dem Küster.
Er steht noch immer am Torbogen.“ *Ziel:* „Sprecht mit Edwin Ashcombe am Torbogen der Abteiruine nördlich
von Oakenshires Westtor.“ *Zwischentext:* „Ihr summt da etwas. Lasst das.“ *Abgabe:* „Das ist eine von
Veyrs Weisen. Er war unser Kantor. // Ich habe ihn begraben, bevor er sie zu Ende geschrieben hatte. Hier
fehlen die letzten vier Takte. Letzte Nacht habe ich sie gehört.“

**125** – *Auftrag:* „Wir legen unsere Toten mit den Füßen nach Osten. Dann sehen sie zuerst das
Morgenlicht. // Die da draußen sind aufgestanden und haben sich umgedreht. Sie sehen alle zur Tür. Legt
acht von ihnen wieder hin, $N. Auf die Himmelsrichtung achte ich nachher selbst.“ *Ziel:* „Erschlagt 8
Eidgebundene Überreste auf dem Abteigelände und kehrt zu Edwin Ashcombe am Torbogen zurück.“
*Zwischentext:* „Sie sind langsam. Aber sie werden nicht müde.“ *Abgabe:* „Acht. Den mit dem krummen
Fuß kannte ich. Er hat uns immer das Holz gebracht. // Ich hole den Spaten.“

**126** – *Auftrag:* „Auf jedes neue Grab gehörte für eine Nacht eine Lampe. Damit der Tote weiß, dass
er gemeint war. // Vier Gräber hier oben hatten nie eine. In jenem Winter starben uns die Leute schneller,
als ich Öl hatte. Hier ist welches. Zündet sie an, bevor jemand anderes ihre Namen ruft.“ *Ziel:*
„Entzündet die vier Grablampen an den Tümpeln, an der Kehre, auf dem Nordrasen und beim Kirchenschiff und
kehrt zu Edwin Ashcombe zurück.“ *Zwischentext:* „Die an den Tümpeln ist die feuchteste. Habt Geduld mit
dem Docht.“ *Abgabe:* „Von hier aus sehe ich drei. Die vierte glaube ich Euch. // Das hätte ich vor
zwanzig Jahren tun sollen.“

**134** – *Auftrag:* „Schwester Mereth hat bei jeder Beisetzung geweint. Die Angehörigen dachten, das
gehöre dazu. Es gehörte nicht dazu. Sie konnte nur nicht anders. // Jetzt weint sie um Leute, die noch
leben. Geht unter den Kreuzgang und sagt ihr, es ist genug.“ *Ziel:* „Besiegt Schwester Mereth mit einer
Gruppe im Hohlen Chor und kehrt zu Edwin Ashcombe vor der Abtei zurück.“ *Zwischentext:* „Man hört sie bis
hierher. Bei Nordwind sogar am Tor.“ *Abgabe:* „Es ist still unter dem Kreuzgang. // Sie bekommt den Platz
an der Mauer. Da ist es nachmittags warm.“

**59** – *Auftrag:* „Oswin schreibt die Namen auf, Mereth beklagt sie. Gesungen werden sie von Veyr. Er
war der beste Kantor, den wir hatten, und er hat nie ein Lied abgebrochen. // Ihm fehlen Stimmen. Er wird
Euch eine Stelle anbieten. Lehnt ab, $N.“ *Ziel:* „Besiegt Kantor Veyr mit einer Gruppe im Hohlen Chor und
kehrt zu Edwin Ashcombe vor der Abtei zurück.“ *Zwischentext:* „Solange er singt, schlage ich kein Buch
mehr auf.“ *Abgabe:* „Hört Ihr das? Ich auch nicht. // Nehmt Euch etwas davon. Die Handschuhe sind meine.
Ich habe mit ihnen lange genug gegraben.“

**127** – *Auftrag:* „Kaplan Dawnmere wartet am Hügelgräberfeld auf ein Ende dieser Weise. Bringt ihm das
Blatt zurück. Ich habe die letzten vier Takte daruntergeschrieben. // Sagt ihm, er soll es nicht vorsingen.“
*Ziel:* „Bringt das Notenblatt zu Kaplan Osric Dawnmere im Barrowfront-Lager westlich der Abtei.“
*Zwischentext:* „Ihr kommt aus dem Osten. Und es ist ruhig hinter Euch.“ *Abgabe:* „Er hat sie zu Ende
geschrieben. Mit zitternder Hand, aber zu Ende. // Ich lege es zu den Karten. Man sollte wissen, wie es
geklungen hat, falls es wieder anfängt.“

**60–62** – Aufträge bleiben, nur Sprecher und Tonfall werden auf Edwin umgestellt; dazu Zwischen- und
Abgabetexte. Beispiel q60: „Veyr singt wieder. Ich hatte ihn so schön hingelegt. // Geht noch einmal
hinunter. Solange jemand ihn unterbricht, bleibt es bei einer Strophe.“

**124** nennt am Ende „Seine Wache ist zu Ende“; das passt und bleibt.

Das Notenblatt ist nur Text, kein Gegenstand.

## 7. Das vierte Buch: Schlüssel, Skriptorium, optionaler Boss

### Einzelner Raum oder ganzer Abschnitt?

| | **A. Skriptorium (Empfehlung [V])** | **B. Neuer Flügel** |
|---|---|---|
| Was es ist | Der vorhandene leere Raum wird verschlossen und bekommt einen optionalen Boss | Neue Räume unter oder über der Abtei, zwei weitere Bosse, eigene Gegner |
| Geometrie | keine, nur Tür und Fenstergitter | neues Weltmodell mit Räumen, Portalen, Licht, Ausstattung, Navmesh |
| Kämpfe | 1 Boss, 1 Helferart | 2–3 Bosse, 2–4 Gegnerarten mit Zaubern, Effekten, Tönen |
| Beute | 1 Tabelle, 7 Gegenstände | 2–3 Tabellen, rund 20 Gegenstände |
| Aufwand | etwa so groß wie Teil 1 | ein Mehrfaches davon |
| Spieldauer | rund 10 Minuten mehr je Lauf | rund 30 Minuten mehr je Lauf |
| Risiko | gering, alles ist erprobt | Sichtbarkeit, Navigation und Kampfbalance in neuen Räumen |

**Empfehlung: A jetzt, B später als eigenes Projekt.** A liefert den gewünschten Ablauf vollständig
(Vorbereitung, Schlüssel, neuer Raum, Boss, Beute) in einem Raum, den heute niemand nutzt. Schlüsselprüfung
und Reihe sind so gebaut, dass B später an derselben Stelle weitergeht; die Geschichte legt den Haken dafür
aus. Die leere Galerie über dem Kreuzgang bleibt als Platz für B frei.

### Die Geschichte dazu [V]

Die Abtei führte vier Totenbücher, nicht drei. Das vierte gehörte **Prior Wystan**, und in ihm standen die
Namen, *bevor* die Leute starben. Oswin, Mereth und Veyr haben ihn mit seinem Buch im Skriptorium
eingeschlossen und den Schlüssel geteilt.

### Die Reihe

```
59 ─> 128  Gruppe  drei Schlüsselstücke bei Oswin, Mereth, Veyr        (zweiter Lauf)
  ─> 129  allein   10 Grabwachs + 5 Hügeleisen, zu Calloran nach Haven
  ─> 130  allein   Schlüssel am Alten Steinring anschlagen, zu Edwin   -> Schlüssel
  ─> 131  Gruppe   Veyr, dann Skriptorium: Prior Wystan               (dritter Lauf)
  ─> 132  täglich  Prior Wystan
```

| Id | Titel (de / en) | Von → bis | Ziel | EP = Klassen-EP, Kupfer |
|---|---|---|---|---|
| 128 | Das vierte Buch / The Fourth Book | Edwin | Oswin, Mereth und Veyr besiegen (drei Zähler) | 1200, 1200 |
| 129 | Eisen mit Gehör / Iron with an Ear | Edwin → Calloran (25), Haven | 10 Grabwachs (289) von 222–224, 5 Hügeleisen (290) von Barrow Skeleton (59) und Risen Laborer (58) | 800, 400 |
| 130 | Der richtige Ton / The Right Note | Calloran → Edwin | Mittelstein im Old Stone Ring (−90, 1075) benutzen (Objekt 56) | 600, 300, Schlüssel (281) |
| 131 | Der Name auf der letzten Seite / The Name on the Last Page | Edwin | Prior Wystan (225) | 1800, 3500 |
| 132 | Eine Seite weniger / One Page Fewer | Edwin, täglich | Prior Wystan (225) | 0, 2800 |

Alle Stufe 10. **Die Schlüsselstücke sind Tötungszähler, keine Gegenstände.** Als Beute gingen sie heute an
ein einziges Gruppenmitglied, und auch an Spieler ohne die Quest, die damit den zweiten Lauf überspringen
könnten. [G] Der Zähler gilt für jeden, der die Quest hat, und nur dann. Wachs und Eisen (q129) werden allein
gesammelt und verhalten sich wie bei allen vorhandenen Sammelquests. Der Weg Haven → Steinring →
Abtei liegt auf den vorhandenen Straßen.

### Tür und Schlüssel

- Die Türöffnung liegt in der Südwand der Eingangshalle bei (−7, 6), daneben drei offene Fenster. [G] Die Tür
  ist wie die Siegel nur per Trigger zu öffnen. Die Fenster bekommen Gitter (`Bars_0x`), durch die man
  hineinsehen, aber nicht klettern kann.
- Daneben sitzt ein benutzbares Schloss. Es öffnet die Tür für die ganze Gruppe, wenn **der Benutzer q130
  abgeschlossen hat und Veyr in dieser Instanz tot ist** (Triggerfunktionen `QuestStatus` und
  `EncounterState`, beide vorhanden [G]). Ein Schlüssel pro Gruppe reicht. Sonst erscheint ein Satz, der sagt,
  was fehlt: „Das Schloss ist verstimmt.“ oder „Unten singt noch jemand. Das Schloss gibt nicht nach.“
- **Warum erst nach Veyr:** Der Raum liegt am Eingang. Ohne diese Bedingung würden Gruppen nur den
  Zusatzboss holen und gehen. So liegt er auf dem Rückweg zum Portal.
- Der Schlüsselbund (281) ist ein seltener, seelengebundener Erinnerungsgegenstand. Geprüft wird die Quest,
  nicht der Gegenstand. Wer ihn wegwirft, sperrt sich nicht aus.
- Das Schloss merkt sich je Instanz, dass es offen ist, und tut danach nichts mehr. Technisch ist es ein
  Questobjekt ohne Questbedingung, das nach dem Benutzen stehen bleibt. Die Absagen sieht die ganze Gruppe als
  Systemzeile; eine Meldung nur für einen Spieler gibt es nicht. [G]
- **Den Kampf beginnt die Gruppe selbst.** Hinter der Tür ist der Raum zunächst leer. Am Südende
  liegt das aufgeschlagene Buch auf einem Pult. Wer umblättert, liest den Satz zur heutigen Seite, und drei
  Sekunden später steht Wystan am Pult. Der Raum ist nur 24 m tief, und so weit reicht auch sein Blick; stünde
  er schon da, wäre das Öffnen der Tür der Kampfbeginn. [G]
- Fünf Sekunden nach Kampfbeginn fällt die Tür zu und geht auf, wenn er stirbt oder die Gruppe scheitert. So
  bleibt der Kampf im Raum. Nach einem Fehlschlag steht Wystan am Pult und wartet; dann beginnt der Kampf
  beim Betreten. Tot erscheint er in derselben Instanz nicht noch einmal.

### Prior Wystan, Keeper of the Fourth Book (225)

Stufe 14, etwas zäher als Veyr (rund 8000 Leben, erster Testwert). Modell und Töne aus dem Bestand der
Abteigegner, eigene Größe und Farbe; Sprechtexte als Text, ohne neue Aufnahme.

1. **Written Name** (alle rund 14 s): ein zufälliger Spieler steht auf der Seite; nach 2 s bricht unter ihm
   Tinte auf und bleibt 12 s als Schadenszone liegen. Der Raum wird nach und nach enger.
2. **Reading Aloud** (alle rund 20 s): 3 s, unterbrechbar, Schattenschaden an der ganzen Gruppe.
3. **Copyists** (bei 65 % und 30 %): zwei Inkbound Scribes (226) erscheinen an den Pulten. Sie greifen
   nicht an und haben wenig Leben, aber solange einer schreibt, kommt „Written Name“ doppelt so oft.
4. **Die aufgeschlagene Seite:** Beim Erstellen der Instanz wird eine von drei Seiten gewürfelt. Wystan
   benutzt dann zusätzlich eine bekannte Fähigkeit: Oswins Guttering Candle (253), Mereths Silent Place (258)
   oder Veyrs Dissonance (260). Beim Umblättern sagt ein Satz, welche Seite aufgeschlagen ist. So
   unterscheiden sich die Läufe, ohne neue Zauber.

Neu sind damit zwei Zauber mit Zonen- und Trefferteil (Muster: 253/254, 255, 258/259). Kein Engine-Code.

### Beute

Eigene Tabelle nach der Regel „genau ein seltener Gegenstand je Boss“ (`docs/loot_design.md`), Stufe 10,
Gegenstandsstufe 15–16. Sie füllt vor allem Lücken; Leder mit Beweglichkeit gibt es heute nicht:

- Selten (282–287): Lederbrust und Lederbeine (Macht, Finesse), Stoffhandschuhe (Macht, Eifer), Kettenhelm oder
  Kettenhandschuhe (Macht), ein Ring für Heiler, ein Einhanddolch oder eine Einhandwaffe.
- Episch, 6 %, eigene Gruppe (288): **Mantle of the Unread Name**, Umhang, Zähigkeit plus je ein kleiner Anteil
  der Hauptattribute, für jede Klasse brauchbar.
- Grüne und Tränke wie bei den anderen Bossen. Icons und Darstellungen aus dem Bestand.

### Texte (deutsche Fassung zur Freigabe)

**128** – *Auftrag:* „Drei Totenbücher habt Ihr mir gebracht. Wir führten vier. // Das vierte gehörte Prior
Wystan. Es liegt im Skriptorium, und er vermutlich auch. Oswin, Mereth und Veyr haben die Tür
verschlossen und den Schlüssel geteilt. Jeder trägt sein Stück noch bei sich.“ *Abgabe:* „Griff, Schaft, Bart.
Drei Stücke Eisen, und jedes summt einen anderen Ton. // Ich bin Küster. Dafür braucht es bessere Ohren.“

**129** – *Auftrag:* „Magister Calloran in Haven hört einem Stein an, ob er krank ist. Er wird auch hören,
was dem Schlüssel fehlt. // Nehmt Wachs von den Toten hier oben mit und Eisen aus den Hügeln. Hier ist lange
nichts anderes mehr geschmiedet worden.“ *Abgabe (Calloran):* „Drei Töne, und keiner davon kennt die anderen.
Wie erfrischend. // Gebt her. Es wird eine Weile dauern, und es wird nicht schön klingen.“

**130** – *Auftrag:* „Er ist ganz, aber er ist stumm. Am Waldrand steht ein Ring alter Steine, der denselben
Ton hält wie Eure Abtei. Fragt mich nicht, warum. Ich frage mich das selbst. // Schlagt den Schlüssel am
Mittelstein an und bringt ihn dem Küster.“ *Abgabe (Edwin):* „Ja. So klang er, wenn der Prior abends
abschloss. // Behaltet ihn. Ich will nicht derjenige sein, der ihn hat.“

**131** – *Auftrag:* „Das Schloss gibt erst nach, wenn unten niemand mehr singt. Bringt also zuerst Veyr zur
Ruhe. Das Skriptorium liegt gleich neben der Eingangshalle. // Prior Wystan schrieb Namen ins vierte Buch,
bevor die Leute starben. Wir hielten das für Fürsorge.“ *Abgabe:* „Die letzte Seite ist herausgerissen. Davor
sind hundert in einer Handschrift, die ich nicht kenne. // Sie sind älter als die Abtei.“

**132** – *Auftrag:* „Er schreibt wieder. Ich höre die Feder bis hier oben. // Nehmt ihm die Seite weg, die
gerade offen liegt.“ *Abgabe:* „Gut. Den hier kannte ich nicht. Umso besser für ihn.“

**Für den Nutzer zur Entscheidung:** Der letzte Satz von q131 („älter als die Abtei“) ist neuer Kanon und der
Haken für einen späteren Flügel. Er beantwortet nicht, wer die Treppe geschlagen hat, legt aber nahe, dass
es vor den Mönchen jemanden gab.

## 8. Gegner, Objekte und Ton vor der Abtei

- **Oathbound Remains (222):** von 6 auf 14 Spawns, damit q125 ohne langes Warten geht. Verteilung: zwei
  an den Tümpeln, zwei an der Kehre, vier auf dem Nordrasen, sechs auf Ostrasen und im Kirchenschiff.
  Höchstens einer steht näher als 15 m an einer Grablampe; wer nicht patrouilliert, sieht zur Tür.
  Abstand zu Edwin mindestens 25 m, keiner auf dem Wegstück direkt vor dem Bogen.
- **Abbey Sentinel (223, Elite):** einer steht bei (126, 345), etwa 4 m neben dem Totenbuch der Wache (50)
  und 10 m neben dem nördlichen (48). [G] q123 ist als Soloquest gedacht, das Entzünden oder Aufheben
  dauert fünf Sekunden und geht im Kampf nicht. Beide Sentinels rücken deshalb an die Außenseiten des
  Kirchenschiffs, mindestens 25 m von Büchern, Lampen und Edwin. **Das ändert eine Platzierung vom 21.12.**
- **Ashen Chorister (224):** bleibt bei (58, 336), sofern die Lampe an den Tümpeln 25 m Abstand hält.
- **Vier Grablampen:** neue Objekte 52–55 nach dem Muster der Totenbücher (48–50): Benutzen zählt für
  q126, vier getrennte Einträge, damit jede Lampe genau einmal zählt. Beim Benutzen gehen sie an und
  brennen, bis sie sich zurücksetzen, wie die Straßenlaternen (Objekt 16, „used display“ [G]). Mesh:
  vorhandene Laternen- und Grabteile.
- **Glocke:** Die Abteiglocke hat kein Seil und ist nie zu hören. [G] Neu schlägt sie zwischen 20 und 24 Uhr
  Spielzeit, **immer eine Minute zu spät und einen Schlag zu viel** (20 Uhr: neun, Mitternacht: dreizehn),
  passend zu Edwins „einen Schlag mehr“. Die Minute Abstand trennt sie von Oakenshires Stundenglocke, die
  denselben Ton benutzt und bis zum Westtor reicht. [G] Umsetzung: fünf Kartentrigger nach dem Muster von 77/78
  (`OnHourOfDay` 20–24, `Delay` 60 s, `PlaySound` mit SoundEntry 263 und festen Anzahlen 9–13), Quelle an der
  Turmspitze (139.7, 49, 345), Radius 230 m, damit man sie am Westtor und an der Gabelung hört. Die Spielzeit
  läuft 1:1 mit der echten Zeit. [G]
- **Abschluss:** Nach der Abgabe von q59 schlägt die Glocke einmal (`OnQuestReward`), und Edwin sagt:
  „Einmal. Das war für ihn.“ Alle in der Nähe hören es; das ist gewollt.

## 9. Landschaft

Vorher-Aufnahmen: `H:/mmo/generated/world/review/hollow-choir/b01…b23`, Karte `before.png`.

| | Ort | Heute | Soll |
|---|---|---|---|
| A | Gabelung am Westtor (59, 498) | Der Pfad geht ohne Zeichen vom Weg ab. Über der Mauer klebt ein Findling (`SM_stone_06`, 2,4-fach, bei 93, 439) auf der Felskuppe. | Ein **Pilgertor**: zwei gebrochene Säulen, Rest eines Sturzes, zwei brennende Laternen, Grabsteine. Der Findling weicht einer Felskante aus Klippenteilen. |
| B | Fels am Aufstieg, x 72–95, z 300–445 | Rund 5700 m² Terrain über 38°, verzerrt und kahl; von jedem Punkt des Wegs im Bild. | Klippenwände aus `Dreamscape/Cliffs`, siehe unten. |
| C | Tümpel (60–72, 336–380) | Gute Stimmung, aber ein fast weißer Farn (`SM_Fern1`, `SM_Fern3`, Wüstenpaket) und immer dieselben zwei schwarzen Bäume. | Farne durch passende Pflanzen ersetzt, mehr Schilf und Totholz am Ufer, eine Grablampe. |
| D | Rasen nördlich und südlich des Kirchenschiffs (130–170, 310–375) | Kahler Rasen, Wiederholungsbäume, ein einzelner runder Laubbaum. | Alter Friedhof: Grabreihen nach Osten, eingesunkene Mauerreste, hohes Gras, Efeu, zwei bis drei große tote Bäume als Blickpunkte. |
| E | Kirchenschiff (Aufnahmen b12–b14) | Leer. | Schutt, umgestürzte Säulen, Bankreste, Bewuchs an den Wänden, Laub am Boden. Ein freier Mittelgang bleibt für Kampf und Laufweg. |
| F | Westliche Senke (−10 bis 50, 310–380) | Flach und leer (b15). | Nur Ränder: Baumgruppen und Büsche über PCG, damit der Blick zur Abtei geführt wird. Kein neuer Ort. |
| G | Blick zurück durch den Bogen (b16) | Dünn. | Ergibt sich aus F und einer Baumgruppe links und rechts der Achse. |

**Turm und Sichtlinien.** Die Turmspitze liegt bei Höhe 50. [G] Vom Westtor und von der Gabelung verdeckt
sie der Berg um 15 bis 17 m, vom Briarwatch-Lager aus steht sie frei. [G] Der Berg wird nicht abgetragen und
der Turm nicht erhöht. An der Gabelung übernehmen Pilgertor und Glocke die Aufgabe des Turms. Auf dem
Weg fehlen bei (62, 360) nur etwa 3 m; dort darf die Terrainkante um bis zu 3 m sinken, wenn sie dabei
nicht begehbar wird und der Weg unverändert bleibt.

**Klippen (B).** Der Nutzer hat reine Terrainwände und Findlinge auf Felswänden abgelehnt und mag große,
gekippte, überlappende Klippenteile, deren Oberkante an den Hang anschließt. Also:
- `SM_Cliff_01…08` (5–14 m groß [G]) mit Faktor 1,5 bis 3, als ein bis drei Weltmodelle zusammengefasst, weil
  einzelne Objekte jenseits von 256 m verschwinden. Vorbild sind die `Bergsee_Cliffs_*.hwmo`.
- Reihenfolge nach Sichtbarkeit: Wand am Fuß des Wegs (x 72–92, z 372–440), Wand links des Aufstiegs
  (80–95, 350–372), Kuppe über dem Tor (85–105, 430–442), Nordflanke (72–92, 300–340).
- Zwischen den Teilen bleibt Terrain sichtbar, aber als bewachsener Absatz. Büsche, Ranken und Gras auf den
  Absätzen; Schutt am Fuß.
- Vor dem Setzen der ganzen Wand entsteht **ein Probeabschnitt von rund 20 m** mit Aufnahmen bei Tag und
  Nacht. **Diese Bilder sieht der Nutzer, bevor der Rest gebaut wird**, weil er zwei frühere
  Felslösungen abgelehnt hat. Passen die Farben der Klippen nicht zum beigen Terrainfels, wird das Klippenmaterial über eine
  eigene Instanz angeglichen, nicht das Terrainmaterial. Erst danach folgt der Rest.

**Vegetation (C, D, F, G)** kommt aus dem vorhandenen PCG-Graphen `AbbeyWoodland` mit neuen oder
geänderten Kontrollflächen. Die Baumliste bekommt mindestens zwei weitere Arten, damit sich nichts sichtbar
wiederholt. Einzelstücke (Pilgertor, Gräber, Kirchenschiff) kommen als Dressing-Pass, damit sie sich mit
`tools/world/dress.py undo` zurücknehmen lassen.

**Unverändert bleiben:** `HollowChoir_WestFront.hkit`, Hof, Portal, Portalgebäude, Umgebungsprofil und Nebel
der Zone 27, der Verlauf des Wegs.

**Kosten.** Bildzeit und Zahl der Zeichenaufrufe werden an vier festen Punkten (Gabelung, Aufstieg, Bogen,
Kirchenschiff) vorher und nachher gemessen. Mehr als 10 % Verlust an einem Punkt wird vor dem Landen
zurückgebaut.

## 10. Doku und Tests

- `docs/world/bible.md` 3.9, 5 und der Quest-Index; `docs/hollow_choir_bosses.md` (der offene Punkt zu
  q58–q61 ist erledigt); Atlas: neuer Ort „Pilgertor“ als `placeholder` mit `ask`.
- `e2e/scenarios/crypt_quest_chain.lua` wird auf die neue Folge umgeschrieben: 123 → 125, 126, 124, 134, 59
  gleichzeitig angenommen, Auswahl mit allen drei Gegenständen, danach 127 und Freischaltung der Dailies.
  `daily_quest_reset.lua` braucht q59 als Vorbedingung.
- Neuer Prüfpunkt: Ein Charakter der Stufe 9 kann allein alle drei Totenbücher und vier Lampen benutzen,
  ohne einen Elitegegner zu wecken.
- Neues E2E-Szenario für Teil 3: Das Schloss verweigert ohne q130 und vor Veyrs Tod, öffnet danach für eine
  Gruppe mit nur einem Schlüssel, Wystan erscheint, alle drei Seiten lassen sich erzwingen, die Beute enthält
  genau einen seltenen Gegenstand, q131 und q132 zählen.
- Tür im Skriptorium: Navmesh von Karte 1 mit `-p` neu bauen, Sichtlinie und Aggro durch die Fenstergitter
  prüfen, Portale des Weltmodells prüfen.
- `docs/loot_design.md` und `docs/hollow_choir_bosses.md` bekommen Wystan, Tür und Beutetabelle.
- Nach Terrain- und Kollisionsänderungen Navmesh neu bauen und einen Weg von der Gabelung bis zum Portal
  sowie zu jeder Lampe prüfen.
- Aufnahmen b01–b23 von denselben Punkten, dazu Tag und Nacht; Lint und Bericht aus `tools/world`; alle
  Tool-Tests; `tools/xp_audit.py` (heute 189 % Abdeckung [G], muss über 120 % bleiben).
- Kein Test im echten Client ist eingeplant außer den vier Messpunkten.

## 11. Fertig, wenn

1. Alle Quests aus Abschnitt 6 laufen im E2E-Test durch, in vier Sprachen, ohne leere Texte.
2. Eine Gruppe nimmt bei Edwin alles an, geht einmal hinein und gibt alles bei ihm ab.
3. Keine der Aufnahmen b01–b23 zeigt noch einen der in Abschnitt 9 genannten Mängel.
4. Eine Gruppe mit einem Schlüssel erreicht und besiegt Wystan, eine ohne Schlüssel kommt nicht hinein.
5. Navmesh, Tool-Tests und Leistungsgrenze sind geprüft; das Ergebnis liegt dem Nutzer als
   Vorher-Nachher-Bilder vor.

## 12. Dem Umsetzer überlassen

Genaue Positionen, Drehungen und Mischungen der Ausstattung, Rüstungswert und Verkaufspreis von 277, Icon und
Darstellung der Handschuhe aus vorhandenen Lederhandschuhen, Form der Grablampen, Namen und Werte der
Beute 282–287, Zahlenwerte und Effekte von Wystans Zaubern, Zwischentexte von q128–q132, englische, französische
und russische Fassungen, Aufteilung in Commits.
