# Tal zwischen Oakenshire und Haven — Bestandsaufnahme der Optik (Dezember 2026)

Eingabe für Plan 1 (Südweg, `docs/superpowers/plans/2026-12-08-valley-south-path.md`) und Plan 3 (Optik).
Spec: `docs/superpowers/specs/2026-12-08-falwyn-valley-concept-design.md`.

## IDs für den Südweg

Ab hier vergeben, mit Abstand zum Ende von `develop`, damit unmergte Branches (Skywright-Quests 95–100,
Nord-Erweiterung) nicht kollidieren:

| Art | develop endet bei | Südweg ab |
|---|---|---|
| quests | 94 | 110 |
| units | 155 | 200 |
| objects | 23 | 40 |
| items | 188 | 250 |
| gossip menus | 32 | 50 |
| conditions | 26 | 50 |
| triggers | 149 | 200 |
| area triggers | 35 | 60 |
| cutscenes | 1 | 10 |
| unit loot | 40 | 60 |
| faction templates | 13 | (bestehende nutzen) |

## Aufnahmepunkte

Aufgenommen mit `mmo_edit --capture-view Worlds/Development/Development.hwld`, Augenhöhe = Gelände + 1,8 m,
Pitch −3°, FOV 70, `--grass --fog --warmup 240 --far-radius 4`, 1920×1080, Mittag (0.5) und Dämmerung (0.8).
Yaw 0 = Norden, 90 = Westen, 180 = Süden, 270 = Osten. Bilder: `artifacts/valley_survey/before/` (nicht committet).

| Nr | Name | x | z | Yaw |
|---|---|---|---|---|
| 01 | Briarwatch, Blick Südwest | −60 | 540 | 135 |
| 02 | Briarwatch, Straße nach Westen | −80 | 515 | 90 |
| 03 | Ostufer an der künftigen Fähre | −265 | 690 | 90 |
| 04 | Waldwege, Blick Süd | −220 | 800 | 180 |
| 05 | Backwater, Nordufer | −160 | 955 | 190 |
| 06 | Barrow-Ridge-Pfad | −100 | 1000 | 100 |
| 07 | Alte Steinbrücke, Ostende | −440 | 378 | 90 |
| 08 | Crossroads Inn | −571 | 440 | 180 |
| 09 | Old Tams Häuschen (Kamera landet im Haus) | −600 | 700 | 270 |
| 10 | Westufer an der künftigen Fähre | −350 | 690 | 270 |
| 11 | Wainbrook-Hof | −700 | 562 | 90 |
| 12 | Kingsroad-Wegstation | −250 | 405 | 90 |
| 13 | Atlas-Ort `kingsroad` (Wachturm nicht im Bild) | −238 | 413 | 90 |
| 14 | Barrowfield, Blick Nord | −475 | 260 | 0 |

## Gefundene Schwächen

**Über das ganze Tal**
- Eine einzige Laubbaumart, gleich groß, gleichmäßig verstreut wie auf einem Raster. Kein Unterholz,
  keine Waldränder, keine Lichtungen, keine Baumgruppen. Wald und offenes Land sehen gleich aus.
- Überall dasselbe Gras mit gelben Blumen, bis an Wasserkanten und Wege. Keine Abwechslung im Boden
  (Erde, Kies, Farn, Schilf, Moos, Felder).
- Fast keine Wege im Bild; wo es Wege gibt, enden sie im Gras ohne Ziel.
- Keine Menschen, keine Tiere, keine Szenen zwischen den Orten. Die Weite ist leer.
- Ufer: Gras läuft bis ans Wasser, kein Schilf, keine Steine, kein Steg, keine Böschung mit Erde.

**Einzelne Orte**
- 01/02 Briarwatch: ein paar Zelte, ein Kessel, ein Stein auf einem Erdfleck. Wirkt wie ein Lager auf
  einer Wiese, nicht wie ein Dorf. Die Straße nach Westen ist im Gras kaum zu erkennen.
- 03/10 Fährstelle: breiter, ruhiger Fluss mit schöner Wasserfläche, aber nur Gras an beiden Ufern.
  Guter Platz, nichts da.
- 04 Waldwege: „Wald“ ist dieselbe Baumverteilung wie auf den Wiesen; kein Waldgefühl.
- 05/06 Backwater: Teich mit Felsrand im Hintergrund, schöne Form, aber kahl (kein Schilf, kein Steg,
  kein Nebel, keine Bewohner).
- 07 Alte Steinbrücke: stärkster Ort des Tals; Brückenbögen gut. Ufer daneben kahl.
- 08 Crossroads Inn: Inn steht, Wegstück mit Zäunen; Umgebung leer.
- 09 Old Tams Häuschen: steht bei (−600, 700), rund 250 m vom Fluss entfernt — ein Fährmann wohnt
  nicht am Wasser.
- 11 Wainbrook: Haus und Feldrand vorhanden, sonst offene Wiese.
- 12/13 Wegstation und Wachturm: nichts Erkennbares im Bild; der Atlas-Ort `kingsroad` liegt nicht beim
  Wachturm.
- 14 Barrowfield: **keine Grabhügel sichtbar** — flache Wiese mit Bäumen. Der Ort trägt den Namen, aber
  nicht das Bild.

## Vergeben: die Fähre (Task 3)

| Art | IDs | Zweck |
|---|---|---|
| unit | 200 | Jory Carrow, Fährgehilfe am Ostanleger (−279, 699) |
| unit | 139 | Old Tam Carrow, verlegt an den Westanleger (−346, 686) |
| gossip menus | 50, 51 | „Übersetzen“ am Ost- bzw. Westanleger |
| triggers | 200, 201 | Übersetzen: Teleport, 1 s Pause, Kamerafahrt; nur außerhalb des Kampfs |
| triggers | 202, 203 | Im Kampf: der Fährmann sagt, warum er nicht ablegt |
| cutscenes | 10, 11 | Kamerafahrt über den Fluss, Ost→West und West→Ost |

Ankunft West (−343, 690), Ost (−282, 695). Eine Kamerafahrt startet nur 30 s nach der letzten; wer
schneller zurückfährt, wird nur übergesetzt.

## Bildvorlage (Nutzer, 8. Dezember 2026)

Zielbild für das Tal: die Demonstrations-Map des Stylized-Forest-Pakets
(`D:\Backup\Unreal\MMO\Content\Stylized_Forest\Maps\Demonstration.umap`), als Teilausschnitt. Darin:
gemischte Gruppen aus Laubbäumen und Kiefern statt eines gleichmäßigen Rasters, offene Lichtungen dazwischen,
bemooste Findlinge, Baumstümpfe und liegende Äste, ein ausgetretener Erdweg, Gras mit Flecken aus gelben und
weißen Blumen und Farn.

Vor dieser Arbeit waren vom Paket importiert: Gräser, Blumen, Sträucher (`FalwynPlains/Plants`), Laubbäume und Kiefern
(`FalwynPlains/Trees`, `Trees`), `Stones/SM_stone_06`, Äste und `SM_log_01` (`Swamp`).

Am 8. Dezember nachimportiert (auf Wunsch des Nutzers): `Stones/SM_stone_01`–`05`, `SM_small_stone_01`–`04`,
`Trees/SM_stump_01`/`02`, `SM_log_01`/`02`, `SM_branch_01`/`02`, `SM_small_branch_01`–`03`, `SM_tree_06`,
`SM_tree_07` (umgestürzter Stamm) und `SM_tree_shrub`. Die sieben Materialien (`Stones/Stone`, `Small_Stone`,
`Trees/Log_Stump`, `Log_02`, `Branch_Stump`, `Stump_03`, `Tree_07`) sind Kopien von `Stone_Cliff.hmat` mit
Moos von oben, wie `M_stone`/`M_log_stump` im Paket. Kollision haben Findlinge, Stümpfe, Stämme und die Stämme
der Bäume; Äste und kleine Steine sind begehbar. Eingesetzt werden sie über die Vorlage `forest_floor`, als zweiter
Pass um jede Szene.
