# Alestia Online · Backlog zum Einstieg in Oakenshire

**Zwischenstand vom 22.12.2026 · Alle Einträge offen**  
Lokaler Debug-Client, 1920 × 1080, enUS, vorhandene Audioeinstellungen. Ein Durchlauf mit Veylora, Mensch, Kriegerin, Stufe 1, auf einem Account mit fünf bestehenden Figuren. Beobachtet im grafischen Client mit Ton. Die Zeitangaben beziehen sich auf die Hörproben dieses Durchlaufs.

**Letzter geprüfter Schritt** · Bei Farmer Haldor „The Boar Problem“ angenommen, Tracker bei 0/10, Zielgebiet auf der Minikarte und nach dem Zoomen auf der Weltkarte gefunden. Die Steuerung wurde danach abgebrochen. Der Hänger bei der automatisierten Eingabe ist kein belegter Spielfehler.

## Was erhalten bleiben sollte

- Die gezupften Saiten und die anschwellenden Streicher passen zur ruhigen Charakterauswahl. Der Wechsel zu Vogelrufen, einzelnen Klaviertönen und der englischen Erzählerstimme gibt dem Dorf einen eigenen Klang. Die Stimme war gut zu verstehen.
- Der Schnitt von der Stadt über die Landschaft zur Figur endet mit Haldor direkt im Blickfeld. Sein gelbes Ausrufezeichen war deutlich und der erste Rechtsklick funktionierte vom Startpunkt aus.
- Haldors Text über die frisch gezogenen Furchen gibt dem Auftrag einen persönlichen Anlass. Nach der Annahme erschienen sofort der Zähler und der gelbe Suchkreis. Die Startkleidung war in Erstellung, Auswahl und Welt wiederzuerkennen.

## P1 · Zuerst bearbeiten

### [ ] OAK-01 · Neu erstellte Figur für „Enter World“ auswählen

**Beobachtung** · Nach erfolgreicher Erstellung erschien Veylora rechts in der Leiste. Name, Modell und goldene Auswahl blieben auf dem vorherigen Stufe-10-Krieger. Ein direkter Klick auf „Enter World“ hätte die falsche Figur adressiert. Ich musste Veylora manuell auswählen.

**Änderung** · Beim ersten aktualisierten Charakterverzeichnis nach erfolgreicher Erstellung die neue Figur auswählen und ins Sichtfeld scrollen. Bei Abbruch oder Namensfehler die bisherige Auswahl behalten.

**Abnahme** · Mit null, einer und fünf vorhandenen Figuren testen. Name, Modell, markierte Karte und Ziel von „Enter World“ zeigen jeweils die neue Figur. Das normale erneute Einloggen behält die bisherige Auswahlregel.

### [ ] OAK-02 · Beim ersten Kartenaufruf Spieler und Questgebiet zusammen zeigen

**Beobachtung** · Die Minikarte zeigte den gelben Kreis südwestlich des Hofs klar. Mit M öffnete sich eine weite Übersicht. Bei „Falwyn Forest“ lagen Spielerpfeil und Beschriftung eng zusammen, der Suchkreis war für mich nicht erkennbar. „Find Me“ half im bereits zentrierten Ausschnitt kaum. Erst ein Klick in die Region zeigte den Kreis gut.

**Änderung** · Beim ersten Öffnen mit aktiver lokaler Quest die Region so einpassen, dass Startpunkt und Suchkreis sichtbar sind. „Find Me“ aus der Weltübersicht auf einen brauchbaren lokalen Maßstab bringen. Eine manuell gewählte Zoomstufe beim erneuten Öffnen respektieren.

**Abnahme** · Nach Annahme von Quest 1 einmal M drücken. Der Spielerpfeil und der gelbe Kreis sind getrennt und frei von Ortsnamen lesbar. „Whole Map“ und anschließend „Find Me“ führen zurück zum lokalen Ausschnitt.

## P2 · Nächster Durchgang

### [ ] OAK-03 · Hörbare Lücke beim Welteintritt schließen

**Beobachtung** · Nach „Enter World“ endete die Orchestermusik abrupt. In der knapp zehnsekündigen Probe war nach dem ersten Moment fast nur Stille zu hören. In der nächsten Probe setzten Vögel und Klavier ein. Zusammen mit dem anfangs scheinbar leeren Ladebalken wirkte das kurz wie ein Stillstand. Die Ladedauer eines Release-Builds ist offen.

**Änderung** · Die letzten Takte kurz ausblenden und während des Ladens ein leises, vorab geladenes Umgebungsbett aus dem Zielgebiet einsetzen. Den Einsatz des Erzählers freihalten.

**Abnahme** · Schnellen und langsamen Welteintritt aufnehmen. Kein harter Musikschnitt, bei aktiviertem Ton keine unbeabsichtigte Stille über zwei Sekunden, keine doppelte Musik und der erste Satz bleibt verständlich. Getrennte Schalter für Musik und Umgebung prüfen.

### [ ] OAK-04 · Die erste Klassenwahl spielerisch erklären

**Beobachtung** · Die fünf Klassen waren durch Symbole, Farben, Haltung und Waffen unterscheidbar. Im sichtbaren Auswahlzustand fehlte eine Erklärung der Spielweise. Bei der Kriegerin stand nach dem Einstieg eine 15 an der ersten Aktion, die Ressource startete bei 0/100. Der Zusammenhang war auf den ersten Blick unklar.

**Änderung** · Den freien Bereich unter der Auswahl für eine kurze Klassenbeschreibung nutzen. Bei der Kriegerin den Weg vom ersten normalen Angriff zur ersten bezahlbaren Fähigkeit erklären. Namen und Kosten mit den tatsächlichen Startfähigkeiten abgleichen.

**Abnahme** · Beim Klassenwechsel aktualisiert sich der Hinweis ohne weiteren Klick. Ein neuer Spieler kann vor dem ersten Kampf die Rolle und die erste sinnvolle Aktion benennen. Im Kampf separat prüfen.

### [ ] OAK-05 · Die erste Ladehilfe auf den Einstieg abstimmen

**Stand** · Den Einstieg erklärt jetzt das [Tutorial](../tutorial.md): Gehen, Haldor ansprechen, Suchkreis, Kampf je Klasse, Beute, Rückweg, mit den tatsächlich belegten Tasten. Ladetipps richten sich inzwischen nach der Stufe des Charakters. Offen bleibt die Abnahme mit jeder Startklasse.

**Beobachtung** · Der erste Ladetipp der allein startenden Kriegerin erklärte F1 bis F5 und sprach ausdrücklich Heiler an. Direkt danach waren Rechtsklick auf Haldor und das Lesen des Suchkreises relevant.

**Änderung** · Beim ersten Welteintritt einen passenden Tipp ausspielen, etwa zum gelben Ausrufezeichen und Rechtsklick. Gruppenhinweise für spätere Ladevorgänge behalten.

**Abnahme** · Beim ersten Einstieg mit jeder Startklasse ist der Hinweis unmittelbar im Dorf anwendbar. Angezeigte Tastenbelegungen stimmen mit den aktiven Bindungen überein.

### [ ] OAK-06 · Haldors erste Begegnung als durchgehendes Gespräch schreiben

**Beobachtung** · Hörbar waren „Greetings“ und beim Annehmen „Farewell, friend“. Dazwischen steht im ersten Fenster der markante Satz über die Furchen. Im Questfenster stellt sich Haldor erneut förmlich vor. Das wirkt wie ein zweiter Gesprächsbeginn.

**Änderung** · Im Questtext direkt an die verwüsteten Furchen anknüpfen. Eine kurze eingesprochene Bauernbegrüßung mit dem bisherigen neutralen Gruß vergleichen. Keine vollständige Questvertonung nötig.

**Abnahme** · Von Rechtsklick bis Annahme erklingt eine Begrüßung. Der Text setzt das Gespräch fort. Ziel, Richtung, Rückgabe und Belohnungen bleiben verständlich. Stimme und Bestätigungston überdecken sich nicht.

## P3 · Visueller Feinschliff

### [ ] OAK-07 · Haar und Schild in der Nahansicht kontrollieren

**Beobachtung** · Bei Mensch, weiblich, Kriegerin, Frisur „Long“, Höhe 100 % ragten in der Nahansicht einzelne blonde Spitzen durch den grauen Kragen. An der Schildseite wirkten die roten Halteriemen aus der Frontansicht teilweise frei schwebend. Die Ursache des zweiten Eindrucks ist offen.

**Änderung und Abnahme** · Die Bereitschaftspose einmal komplett drehen, Haarspitzen am Kragen und Kontakt der Schildriemen mit dem Unterarm prüfen. Bestätigte Durchdringungen gezielt korrigieren. Gegenprobe mit kurzen Haaren und beiden Größenextremen.

### [ ] OAK-08 · Harte Kachelgrenzen auf der Weltkarte prüfen

**Beobachtung** · In der ersten Übersicht waren an der nordwestlichen Küste treppenförmige Rechtecke sowie um Falwyn Forest ein deutlich dunklerer rechteckiger Kartenblock sichtbar. Der Eindruck blieb bei „Find Me“ bestehen.

**Änderung und Abnahme** · Die betroffenen Zoomstufen mit fertig geladenen Kacheln vergleichen. Fehlende Kartengrafik, Übergänge und beabsichtigte Verdeckung getrennt prüfen. Küste und Regionsränder sollen beim Zoomen zusammenhängend bleiben.

## Offener Testabschnitt

Mit Veylora bei 0/10 fortsetzen. Weg zum ersten Eber ohne Koordinaten finden. Danach Reichweite, Wutaufbau, Lesbarkeit von Treffern und Blocken, Verhältnis von Schritten, Musik und Kampfton, Beute, Erholung, Wiederholung bis 10/10 und Rückgabe prüfen. Die angezeigten 75 Kupfer sowie je 175 Charakter- und Klassen-EP mit der tatsächlichen Gutschrift abgleichen. Bisher liegen dazu keine Spielergebnisse vor.
