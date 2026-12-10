# Änderungen

## 0.0.31 - 2026-12-10

### Neu
- **Warnung beim Beenden:** Team Buddies speichert nie von selbst. Gespeichert wird nur im Hauptmenü unter
  OPTIONS > SAVE, und bei der Frage danach ist NO vorausgewählt. Schließt du das Spiel mit geschafften Levels, die
  noch auf keiner Memory Card sind, fragt der Port jetzt nach, ob du wirklich beenden willst. „Nein“ ist
  vorausgewählt, dann geht das Spiel weiter und du kannst erst speichern. Ohne neuen Fortschritt beendet das Spiel
  wie bisher sofort. Online fragt nur der Host, denn der Spielstand landet auf seiner Memory Card.
- Online spielt 0.0.31 weiter mit 0.0.29 und 0.0.30 zusammen.

## 0.0.30 - 2026-12-10

### Behoben
- **Welt wechseln:** Auf der Weltkarte der Story stehen oben „◄ L1“ und „R1 ►“, damit wechselst du die Welt. Auch
  im Auswertungsbildschirm nach einem Level steht „◄ L1“, dort blätterst du damit zur Statistik. Bisher zeigte
  das Spiel dort das PlayStation-Zeichen „L1“, und man wusste nicht, welche Taste das ist. Jetzt steht dort wie bei
  den anderen Knöpfen deine Taste: auf der Tastatur die belegte Taste (sonst F für L1 und Shift für R1), am
  Xbox-Controller LB und RB.
- Online spielt 0.0.30 weiter mit 0.0.29 zusammen.

## 0.0.29 - 2026-12-10

### Neu
- **Story online zu zweit (Coop):** Seid ihr in einer Online-Sitzung zu zweit, landet ihr nach dem Start im
  Hauptmenü. Dort wählt der Host:
  - **SINGLE:** Ihr spielt zusammen die Story.
  - **MULTI:** Es geht wie bisher in die Battle-Auswahl.

  In der Story steuert der Host die Menüs, und der Spielstand landet auf seiner Memory Card. In den Levels seid ihr
  beide im selben Team. Jeder steuert seinen eigenen Buddy und sieht seine eigene Sicht im Vollbild, mit eigener
  Anzeige. Gelb und die anderen Gegner bleiben Computer.
  - Zum Start bekommt Spieler 2 einen eigenen Buddy aus einer Kiste, falls das Team sonst nur einen hätte.
  - Mit Dreieck wechselt jeder zu einem freien Buddy des Teams. Den Buddy des anderen schnappt ihr euch nie weg.
  - Stirbt dein Buddy, übernimmst du den nächsten freien. Ist gerade keiner frei, schaust du bei deinem Partner
    zu, bis wieder einer frei ist (zum Beispiel ein neuer aus einer Kiste).
  - Nach dem Level sind die Menüs wieder für einen Spieler, und das nächste Level spielt ihr wieder zu zweit.
  - Mit drei oder mehr Spielern geht es wie bisher direkt in die Battle-Auswahl. Die Trainingslevel bleiben für
    einen Spieler.
- Online spielt diese Version nur mit 0.0.29 zusammen. Updatet also beide.

## 0.0.28 - 2026-12-10

### Behoben
- Das Spiel friert nicht mehr mitten im Level ein, weder im Story-Modus noch online. Ursache war eine flachere
  Kamera (`camera_angle` unter 45°): Sie zeigt mehr von der Karte, und das Spiel schrieb dann mehr Grafik in seinen
  Zeichenpuffer, als hineinpasst. Eine Prüfung gibt es im Original nicht, also landete der Rest in den Modellen des
  Levels. Online traf es einen am schnellsten, weil jeder Rechner die Ansichten aller Spieler baut. Jetzt hat jedes
  Bild doppelt so viel Platz (der Emulator zeichnet ein Bild sofort, die zweite Hälfte des Puffers ist frei). Wird es
  trotzdem eng, geht die Kamera für alle ein Stück nach oben und danach langsam wieder auf deinen Winkel zurück.
- Sollte der Zeichenpuffer doch einmal überlaufen, steht das im Log (`draw buffer: …`).

### Geändert
- Online spielt 0.0.28 nur mit 0.0.28 zusammen (der Spielcode zeichnet anders). Alle Mitspieler brauchen das Update.

## 0.0.27 - 2026-12-08

### Neu
- Die Buddies im Launcher sind jetzt die echten aus dem Spiel: Modell, Teamfarben und Kisten liest der Launcher beim
  Start von deiner eigenen Disc (nichts davon steckt im Download). Auf der Spielseite leben sie: Sie atmen,
  blinzeln, schauen zur Maus, hüpfen, wenn die Maus über sie fährt, drehen sich bei einem Klick einmal um sich
  selbst, und ab und zu winkt einer. Unter „Wer spielt“ sitzt für jeden Spieler ein Buddy in seiner Teamfarbe,
  freie Plätze schlafen grau. Sie bewegen sich nur, solange der Launcher im Vordergrund ist. Ohne Disc stehen dort
  schlichte Farbpunkte.
- Spielzeit: Unter der Überschrift steht, wie lange du über den Launcher schon gespielt hast und wann zuletzt
  (`play_time` und `last_played` in teambuddies.ini).
- „Was ist neu“: Nach einem Update zeigt der Launcher einmal, was sich seit deiner letzten Version geändert hat
  (`notes_seen` in teambuddies.ini); „Alle Patch-Notes“ öffnet die ganze Liste.

### Geändert
- Der Launcher zeichnet schneller: Farbverläufe und Textgrößen rechnet er einmal aus statt bei jedem Bild.
- Online spielt diese Version mit 0.0.26 zusammen (der Spielcode ist derselbe).

## 0.0.26 - 2026-12-08

### Geändert
- Der Launcher sieht neu aus: Die Spielseite beginnt mit den vier Teams um einen Kistenstapel im grünen Licht,
  „Spielen“ leuchtet (mit der Maus darüber heller), die Karten sind von oben beleuchtet, die Tasten sehen aus wie
  echte Tastenkappen, und hinter jeder Seite liegt weiches grünes Licht. Online spielt diese Version mit 0.0.25
  zusammen (der Spielcode ist derselbe).

### Neu
- Eine private Ein-Datei-Version als Sicherungskopie: `python tools/make_bundle.py <Disc .cue oder .bin> <ziel.exe>`
  (nach build.bat) baut eine einzige exe mit Launcher, Spiel, SDL3.dll und deiner Disc darin. Beim Start entpackt
  sie das Spiel nach %LOCALAPPDATA%\Team Buddies Benogs Edition (dort liegen auch Einstellungen und Spielstände)
  und spielt die Disc direkt aus sich selbst: keine Disc auswählen, nichts installieren. Sie aktualisiert sich
  nicht selbst; für eine neue Version baust du sie neu. Sie enthält deine Disc, also behalte sie für dich: nie
  weitergeben oder veröffentlichen. Ihr Launcher zeigt unten nur das Spiel und „Spielen“, denn es gibt keine andere
  Disc zur Auswahl.

## 0.0.25 - 2026-12-07

### Neu
- Die Kampfzeit wählst du selbst: BATTLE LIMIT in Battle Select geht von 1 bis 99 Minuten, Minute für Minute
  (links oder rechts gedrückt halten, dann zählt es weiter), statt SHORT, MEDIUM und LONG. Die Zeile zeigt die Zeit
  (12:00), und die Uhr im Kampf startet genau dort, lokal und online; online wählt Spieler 1 sie wie den Rest.
  Kampftypen mit Punktelimit behalten es hinter den Zeiten. Online brauchen alle diese Version (der neu
  kompilierte Spielcode hat sich geändert).

## 0.0.24 - 2026-12-07

### Neu
- Das Pausemenü im Kampf (Esc) geht mit der Maus wie die anderen Menüs: auf CONTINUE, CAMERA, MAP, OPTIONS oder
  EXIT GAME zeigen und klicken, genauso auf jeder Seite dahinter (Sound, Bildposition, Controller, die
  Kamera-Auswahl, YES / NO). Auf der Sound-Seite setzt ein Klick auf einen Lautstärkebalken die Lautstärke genau
  dort; Taste halten und ziehen schiebt sie.

### Geändert
- Die Intros (Logos und Introfilm) überspringst du mit einem Klick einer der beiden Maustasten oder mit Esc, so
  wie mit Start.
- Esc auf einer Seite des Pausemenüs (OPTIONS, CAMERA, ...) geht von dort zurück, wie △; auf der ersten Seite geht
  der Kampf weiter wie bisher.

## 0.0.23 - 2026-12-07

### Neu
- Installieren im Launcher: Er legt deine Disc einmal in den Spielordner (Ordner `disc`), danach brauchst du deine
  eigene `.cue` und `.bin` nicht mehr. Auf demselben Laufwerk dauert das nur einen Moment und braucht keinen
  zusätzlichen Platz, sonst wird kopiert.
- Ein Disc-Abbild ohne `.cue` geht auch: Wähl einfach die `.bin` selbst aus.

### Behoben
- Die Sprachauswahl am Anfang geht mit der Maus: Die Pfeile wechseln die Sprache, ein Klick woanders wählt sie.

## 0.0.22 - 2026-12-07

### Neu
- Die Maus in den Spielmenüs: Zeigen auf ein Feld, eine Zeile oder ein Wort markiert es, ein Klick wählt es aus.
  Die Pfeile neben einer Einstellung ändern sie, die Tastenzeilen (SELECT, BACK, CONTINUE, START) sind
  anklickbar. Auch online.

## 0.0.21 - 2026-12-07

Benogs Edition: gebaut für die europäische Disc (SCES-01923), auf Basis von Team Buddies Revival PC 0.9.0.

### Neu
- Die europäische Disc (SCES-01923) läuft, mit 50 Hz wie das PAL-Original, auch online.
- Mit der Maus zielen im Kampf: Die Maus dreht die Kamera frei, dein Buddy schaut dorthin, wohin sie zeigt, ein
  Linksklick schießt.
- Der rechte Stick des Controllers dreht die Kamera auch.
- Neue Einstellungen mouse, mouse_sensitivity, camera_stick und mouse_*.
- Kamerahöhe: Pfeil hoch und runter stellen ein, wie steil die Kampfkamera nach unten schaut (15 bis 85 Grad),
  links und rechts drehen sie. Im Launcher gibt es einen Regler dafür, und der Winkel bleibt gespeichert. Auf
  Wunsch neigst du sie frei mit der Maus.
- Esc pausiert einen Kampf offline und geht in den Menüs zurück; in den Menüs klickt die Maus, geht zurück und
  scrollt.
- Launcher: Einstellungen für Mausgeschwindigkeit, Kamerahöhe, freies Neigen und den rechten Stick, und eine
  Maus-Seite für die Maustasten.
- Four Fords und The Great Flood gibt es auch auf der europäischen Disc, mit ihren Namen und Ladebildern.
- Online ist auf der europäischen Disc jeder Kampf, jedes Spielzeug und jede Option offen, wie auf der USA-Disc.
- Der Launcher in den Farben von Ben-Cards; Updates kommen aus den eigenen Releases der Benogs Edition.
- Der Launcher auf Deutsch: Er folgt der Sprache des Systems, oder du wählst sie unter Einstellungen, Spiel,
  Sprache.
- Mehr Platz in den Einstellungen: Maus & Kamera hat einen eigenen Reiter, der Cache ist jetzt unter Spiel.

### Geändert
- Neue Standardtasten: WASD zum Laufen, Leertaste springt, E für Aktionen, Q wechselt den Buddy. Alte Ini-Dateien
  mit unveränderten Tasten bekommen sie auch.
- Die Pfeiltasten laufen nicht mehr: Sie bewegen die Kamera.
- Online brauchen alle diese Version, sie spielt nicht mit 0.9.0 oder älter.
- Die europäische und die USA-Version können online nicht zusammen spielen.

## 0.9.0 - 2026-12-05

### Neu
- Raumliste online: offene öffentliche Räume durchsehen und direkt beitreten.
- Schnell-Chat online: GG, WAIT, GO, THANKS (L1/R1/L2/R2 oder Umschalt+F1 bis F4).
- Serienstand nach jedem Death Match online.
- Online steht der Ping aller Spieler oben rechts.
- Neue Option frame_rate_low_latency für die Zwischenbilder.

### Geändert
- Ein einzelner Spieler mit Lag friert nicht mehr den ganzen Raum ein.
- Online brauchen alle 0.9.0, es spielt nicht mit 0.8.1 oder älter.
- Runde Radarkarte für 3 oder mehr Spieler online.
- HOST GAME heißt jetzt CREATE ROOM, öffentlich oder privat.
- Die Basen auf Battle Hill liegen mit 3 oder mehr Spielern online weiter auseinander.
- Kleinerer FPS-Zähler.
- Weniger Eingabeverzögerung unter Windows, läuft besser mit VRR-Bildschirmen.
- Der Ton liegt näher am Bild.
- Braucht weniger Grafikspeicher.
- Der KI-Bildercache hat keine Größengrenze mehr.
- Die Online-Anleitung in PLAYING.md ist wieder aktuell.

### Behoben
- Keine dunklen Punkte mehr um durchsichtige Sprites, wenn der Texturfilter an ist.
- Der Menücursor rutscht bei hohen Bildraten nicht mehr über die Zeilen.

## 0.8.1 - 2026-12-03

### Neu
- Neue Karte: The Great Flood (2 bis 6 Spieler). Alle brauchen dieses Update, um zusammen zu spielen.
- Der KI-Texturfilter speichert seine Bilder auf der Festplatte, so sind sie beim nächsten Spielen sofort da.
- Ein Knopf „Cache leeren“ für diese Bilder im Grafik-Reiter des Launchers.
- Der KI-Texturfilter wirkt jetzt auch im Kampf: Einheiten, Kisten und Boden.

### Geändert
- Überarbeiteter Launcher.
- Weicher Ton ist jetzt für alle an.

## 0.8.0 - 2026-12-01

### Neu
- Neuer Knopf „Empfohlen“ im Grafik-Reiter des Launchers.
- Neuer Texturfilter „KI“ neben xBR.
- Schärfere Filme.
- Keine wackelnden 3D-Modelle mehr.

### Geändert
- Flüssiger auf Mac und Linux mit V-Sync.
- Der xBR-Filter schont deinen PC mehr.
- Schärfere Kartentitel im Park mit HD-Text.

### Behoben
- Der Speicherverbrauch wächst auf Mac und Linux nicht mehr, während das Spiel minimiert ist.
- Menüs, Ladebildschirme und Filme werden im Breitbild nicht mehr gestreckt.

## 0.7.0 - 2026-11-30

### Neu
- Four Fords hat einen neuen Aufbau: Teiche um zwei der Furten, Kisten, die auf die Furten fallen, mehr Kiefern
  auf dem Hügel in der Mitte und Tunnel in den Ecken, die dich in die gegenüberliegende Ecke bringen. Alle
  brauchen dieses Update, um zusammen zu spielen.
- Weicher Ton: eine neue Einstellung im Launcher, die den Ton des Spiels etwas weicher macht. Am Anfang aus.

### Geändert
- Das Spiel startet unter Windows schneller.
- Glattere Kanten und weniger Flimmern, wenn das Spiel viel schärfer gezeichnet wird als dein Bildschirm.
- Kämpfe machen der Grafikkarte etwas weniger Arbeit.
- Online verbindet das Spiel die Spieler öfter direkt miteinander, so laufen weniger Kämpfe über den Server. Mit
  Freunden auf der älteren Version kannst du weiter spielen.
- Das Spiel kann seinen Online-Port jetzt an mehr Arten von Heimroutern öffnen, unter Windows, Linux und macOS.
  Beim Verlassen schließt es den Port wieder.

### Behoben
- Schnelles Laden geht wieder, wenn du allein gegen den Computer spielst.

## 0.6.1 - 2026-11-29

### Neu
- Battle Hill geht jetzt online mit 3 oder 4 Spielern im Death Match. Alle brauchen dieses Update, um zusammen zu
  spielen.
- Ist das Spiel online langsam, zeigt die Logdatei jetzt, ob das Internet oder der Computer schuld ist.

### Behoben
- Four Fords hat jetzt einen eigenen Ladebildschirm statt dem von Quarrelsome Quarry.

## 0.6.0 - 2026-11-29

### Neu
- Analogstick: Buddies laufen mit dem linken Stick eines Controllers in jede Richtung, nicht nur in 8. Im
  Launcher (Steuerung) abschaltbar, dann spielt es sich wie vorher. Online gilt die Wahl des Hosts für alle
  (Protokoll 11).
- Eigene Tasten: Der Reiter „Tasten“ in den Einstellungen des Launchers legt jede Taste (bis zu zwei) und jede
  Controller-Taste auf jede PlayStation-Taste, mit „Seite zurücksetzen“ für die Standardbelegung; die
  Tastenhinweise im Spiel zeigen die gewählten Tasten. Auch in teambuddies.ini (key_*, pad_*; dort auch
  Vorspulen). Die Eingabe bleibt auf deinem PC: Online braucht dafür kein Update.
- Capture mit 5 oder 6 Spielern online, mit zwei neutralen Teams statt vier; auch Spieler 5 und 6 können auf dem
  Ergebnisbildschirm Auszeichnungen bekommen (Protokoll 11).
- Battle Hill im Death Match mit 5 oder 6 Spielern online (vorher nur mit 2), mit vier weiteren Basen um die Mitte
  der Karte (Protokoll 11).
- Four Fords, eine neue Death-Match-Karte am Ende der Liste in Battle Select: vier Inseln mit zwei Bächen, die sich
  an einem Hügel kreuzen, gebaut beim Spielstart aus den Grafiken deiner eigenen Disc. Offline 2 bis 4 Spieler,
  online 2 bis 6 (5 und 6 bekommen zwei weitere Basen in der Nordwest- und der Südostecke) (Protokoll 11).
- Online-Gruppe: In Battle Select und Team Select öffnet Dreieck ein Menü, in dem ein Spieler die Gruppe verlassen
  und Spieler 1 sie für alle auflösen kann. Alle anderen spielen weiter; wer geht, landet wieder im Online-Menü.
- Update-Fenster: Findet der Launcher beim Öffnen eine neue Version, fragt er einmal und zeigt, was darin neu ist.
  „Jetzt updaten“, „Später“ (fragt beim nächsten Mal wieder) oder „Diese Version überspringen“ (kein Fenster mehr,
  bis eine neuere kommt; die Seitenleiste bietet sie trotzdem an). Esc ist „Später“; Tastatur und Controller gehen
  auch.

### Geändert
- Weniger CPU-Last, während das Spiel auf das nächste Bild wartet (Windows: ein hochauflösender Timer), bei
  gleichem Bildtakt.
- Online: Die Radarkarte ist wieder da, ohne die Buddies der anderen Spieler: die Karte, die Basen und dein
  eigenes Team. Mit 3 oder mehr Spielern sitzt sie oben links und wird rot, während deine Basis angegriffen wird,
  wie das Radar mit 2 Spielern.
- Team Select online: Die Marken HOST / READY / LEFT sitzen etwas weiter rechts, weg von den Spielernamen.

## 0.5.0 - 2026-11-28

### Neu
- Online: bis zu 6 Spieler in einem Kampf, per Raumcode oder Quick Match (Capture bleibt bei 4). Spieler 5 und 6
  haben eigene Farben, und jede Karte bekommt für sie zwei weitere vollständige Basen, jede mit Haus und Flagge.
  Mit 5 oder 6 Spielern kann jedes Team bis zu 4 Buddies haben, wie mit vier Spielern.
- Online, 5 oder 6 Spieler: Auf Chocks Wahay! ist der Gürtel hoher Klippen am Kartenrand jetzt ebener Boden, so
  reichen die vier Inseln bis an den Rand. Die Kanten zwischen den Inseln und der Mitte bleiben, wie sie waren.
- Online, 5 oder 6 Spieler: Auf den Karten für Bomb-Ball und Domination (Flog Raw, Slippery Pop Shot, Virtual
  Brutality, A Nile-ation) liegen die Basen von Spieler 5 und 6 mit Haus und Flagge jetzt an ausgesuchten Stellen.
- Online, 5 oder 6 Spieler: neue Fassungen von sechs Death-Match-Karten (Quarrelsome Quarry bis Temple Tantrum),
  mit umgeformtem Gelände, neu bemaltem Boden und Wasser, versetzten Basen, Häusern und Flaggen und neuen
  Abwurfzonen für Kisten. Space City und alle anderen Modi bleiben, wie sie waren. Online müssen beide Kopien
  aktuell sein (Protokoll 10).
- Schnelleres Laden: Ladebildschirme dauern jetzt etwa eine Sekunde statt bis zu 12 Sekunden. Das geht auch
  online: Dort dauert das Laden so lange, wie der PC des langsamsten Spielers braucht. Abschalten kannst du es mit
  `fast_loading = false` in der Einstellungsdatei.

### Geändert
- Online: Jeder Kampf beginnt jetzt mit neu gemischten Basen der Teams.
- Online: In einem Spiel per Raumcode oder Quick Match bleiben jetzt beide Spieler im Match, wenn ihre Verbindung
  zueinander abreißt: Der Host leitet ihre Züge weiter. In einem Spiel per Adresse verlässt es einer von ihnen
  weiterhin.
- Online: Wartet das Spiel länger als eine Sekunde auf einen Spieler, zeigt es jetzt, auf wen es wartet und
  ungefähr wie viele Sekunden noch bleiben, bevor es ohne ihn weitergeht, statt eines stehenden Bildes.
- Online: Jede Karte, jeder Kampftyp, jedes Spielzeug und jede Option ist wählbar, egal wie weit du in der
  Geschichte bist. Dein Spielstand ändert sich nicht, und offline gilt weiter dein eigener Fortschritt.
- Der Launcher sucht Updates jetzt unter der neuen GitHub-Adresse des Projekts (das Projektkonto wurde
  umbenannt).
- Online, 5 oder 6 Spieler: Bomb-Ball wird in den vollsten Momenten nicht mehr langsamer; das Spiel bekommt in
  diesen Kämpfen jetzt mehr CPU-Zeit, egal welche CPU-Geschwindigkeit eingestellt ist.
- Online: Alle brauchen diese Version, um zusammen zu spielen. Eine ältere Version kann keiner neueren beitreten.
- Online: Bekommt HOST GAME keinen Raumcode (etwa wenn der Matchmaking-Server nicht läuft), sagt der Warteraum
  jetzt, warum.
- Online: TEAM SELECT zeigt keine Stärkesterne mehr, weil jedes Team immer mit voller Stärke spielt. Mit 5 oder 6
  Spielern zeigt der Bildschirm alle sechs Spieler nebeneinander.
- Selbst bauen: `build.bat`, `build.sh` und `build_mac.sh` nehmen `misses.txt` nur, wenn du `misses` angibst. So
  baut jede Plattform dasselbe Spiel, und das braucht das Online-Spiel.

### Behoben
- Online: Manche Matches (gesehen bei Bomb-Ball) konnten mittendrin mit „the games diverged“ stehen bleiben.
- Online: Kämpfe mit 4 Spielern laufen nicht mehr in Zeitlupe.
- Online: Verlässt der Host mitten im Kampf das Spiel, behältst du dein Team und deine Kamera bis zum Ende dieses
  Kampfs.
- Online: Mit 2 Spielern konnten kleine Pfeile neben der versteckten Radarkarte noch zeigen, wo der andere Spieler
  war.
- Online: Einem Raum oder einem Quick Match beizutreten konnte sofort mit „No answer from the host“ scheitern.
- Online: Während das Spiel auf einen Spieler mit abgerissener Verbindung wartet, schreibt die Logdatei nicht mehr,
  das Spiel sei eingefroren.
- Online: Verlor ein Spieler die Verbindung zu mehreren anderen, konnte auch ein zweiter Spieler aus dem Match
  fliegen. Jetzt fällt nur dieser eine Spieler heraus.
- Online, 5 oder 6 Spieler: Im zweiten und jedem späteren Kampf einer Sitzung behielten Spieler 5 und 6 den ganzen
  Kampf über die Kamera vom Kampfende (schwarze Balken oben und unten, die meisten Anzeigen weg).
- Linux, Mac: Friert das Spiel ein, gehen die Details, die es in die Logdatei schreibt, nicht mehr teilweise
  verloren.
- Launcher (Mac): Die Karte nach einem Update zeigte ein paar zufällige Zeichen statt „Restarting…“.
- Launcher: Ein kurzes Tippen auf ein Einstellungsmenü konnte von selbst eine Option wählen, statt das Menü zu
  öffnen.
- Launcher: Während ein Update installiert wird, lässt sich das Spiel nicht mehr starten, und wer den Launcher in
  diesem Moment schließt, verliert keine Dateien mehr. Wurde ein Update abgebrochen, repariert der Launcher es
  beim nächsten Start.
- Launcher: Nach einem abgebrochenen Update (etwa durch einen Stromausfall) starten Launcher und Spiel trotzdem.
  Nur unter Windows mit dem Spiel auf einem FAT- oder exFAT-Laufwerk gibt es eine sehr kleine Chance, dass nicht:
  Dann entpack die neue Version einfach über den Spielordner.
- Launcher (Windows): Updates gehen auch, wenn die Dateien des Spiels schreibgeschützt sind.
- Launcher (Mac): Updates gehen jetzt, wenn das Spiel auf einem exFAT- oder FAT-Laufwerk liegt.
- Launcher: Nach „Disc-Abbild nicht gefunden“ merkt er sofort, wenn die fehlende Datei wieder da ist.
- Launcher (Linux, Mac): Scrollen mit Mausrad oder Trackpad lief bei „natürlichem Scrollen“ falsch herum.
- Launcher (Mac): Die Anzeige-Seite nennt jetzt die richtige Taste für Vollbild (Option+Return).
- Ein falsches Disc-Abbild, das dem Spiel direkt übergeben wird, wird nicht mehr als deine Disc gespeichert.
- Linux, Mac: Das Spiel merkt sich jetzt das Vollbild, wenn du es mit dem Knopf oder Kürzel des Fensters umschaltest.
- Linux, Mac: Das Spiel zeichnet nicht mehr weiter, während sein Fenster minimiert ist.
- Linux, Mac: Mit zwei oder mehr Controllern konnte das Abstecken eines Controllers die Tasten und das Rumpeln der
  anderen durcheinanderbringen.
- Mac: Volle Kämpfe konnten in Zeitlupe hängen bleiben, bei etwa 45 Bildern pro Sekunde.
- Mac: Die Online-Meldungen kommen jetzt nach vorn, und Namen mit Anführungszeichen werden richtig angezeigt.
- Online: Ein zweites Spiel zu hosten, ohne neu zu starten, konnte das Router-Ergebnis des ersten anzeigen.
- Online: Trat ein Spieler genau dann bei oder ging, als der Host Start drückte, konnte das Match mit Spielern
  beginnen, die einander nicht erreichen.
- Online: Reißt nur die Verbindung zwischen zwei Spielern ab, verlässt jetzt einer von ihnen das Match statt beide.
- Online: Eine beschädigte oder doppelte Startnachricht kann das Spiel nicht mehr abstürzen lassen.
- Online: Eine sehr große Eingabeverzögerung konnte das Spiel einfrieren. Jetzt ist bei 15 Bildern Schluss.
- Online: Mit 5 oder 6 Spielern konnte ein Death Match mit GHOSTS das Spiel kaputtmachen.
- Online: Deine GHOSTS-Wahl in BATTLE SELECT ging nach TEAM SELECT verloren.

## 0.4.0 - 2026-11-23

### Neu
- Online-Spiel für bis zu 4 Spieler, jeder an seinem eigenen PC mit dem ganzen Bildschirm. Drück im Hauptmenü auf
  ONLINE: QUICK MATCH bringt dich in ein Spiel mit anderen, und HOST GAME gibt dir einen kurzen Raumcode, den deine
  Freunde bei JOIN GAME eintippen. Keine Router-Einstellungen und keine IP-Adressen nötig.
- Ein Warteraum im Spiel zeigt, wer beigetreten ist, wie gut die Verbindung ist und wer bereit ist. Dann wählt der
  Host den Kampf, jeder Spieler eine Farbe, und der Host startet. Jedes Team bekommt fünf Sterne.
- Eine erste Mac-Version für Macs mit Apple Silicon (M1 oder neuer), mit derselben scharfen Grafik, demselben
  Launcher und Online-Spiel mit Windows-PCs. Noch experimentell.
- Linux hat jetzt auch den Launcher: Disc wählen, Einstellungen ändern, Patch-Notes lesen und auf „Spielen“
  drücken. Er hält das Spiel auch für dich aktuell.

### Geändert
- Online: Geht ein Spieler oder verliert er die Verbindung, spielen die anderen weiter, und eine kurze Meldung
  sagt, wer gegangen ist. Geht der Host, endet das Spiel für alle. Alle brauchen diese Version, um zusammen zu
  spielen.
- Online: flüssigere Spiele mit weniger kurzen Pausen.
- Online: Die Radarkarte ist versteckt, so sieht niemand, wo die anderen Spieler sind.
- Das Hauptmenü startet keinen Demo-Kampf mehr, wenn du es in Ruhe lässt. Es wartet auf dich.

### Behoben
- Bei hohen Bildraten zerfällt ein Buddy, der sich schnell umdreht, nicht mehr in schwarze Zacken, und dünne helle
  Linien flimmern nicht mehr über das Wasser.
- Breitbild: Boden und Landschaft am linken und rechten Bildrand fehlen nicht mehr.
- Linux: Das Spielfenster zeigt das Team-Buddies-Symbol statt eines leeren.

## 0.3.0 - 2026-11-02

Ab dieser Version aktualisiert sich der Windows-Launcher selbst. Wer von 0.1.0 oder 0.2.0 kommt, entpackt diese
Version einmal über den alten Ordner; Einstellungen und Spielstände bleiben.

### Neu
- FPS-Zähler: Drück im Spiel Umschalt+F10 (oder schalte ihn im Launcher unter Einstellungen > Anzeige ein), dann
  steht deine Bildrate oben links.
- Der Windows-Launcher aktualisiert sich jetzt selbst. Ist eine neue Version da, klick auf „Jetzt updaten“, und er
  lädt sie herunter und installiert sie; Einstellungen und Spielstände bleiben, wie sie sind. Die Suche nach
  Updates kannst du unter Einstellungen > Spiel abschalten.
- Die Bildschirmauflösung für das Vollbild wählst du im Launcher (Einstellungen > Anzeige).
- Die Auflösung kann sich jetzt nach deinem Bildschirm richten: Wähl die erste Möglichkeit unter Einstellungen >
  Grafik > Auflösung, dann zeichnet das Spiel das Bild gerade so scharf, dass es deinen Bildschirm füllt (oder
  dein Fenster, auch wenn du es größer oder kleiner ziehst).
- Die Lautstärke geht jetzt bis 200 %, für den Fall, dass das Spiel zu leise ist.
- Discord-Status: Dein Discord-Profil zeigt, dass du Team Buddies spielst und ob du im Menü oder im Kampf bist.
  Abschalten kannst du das unter Einstellungen > Spiel.

### Behoben
- Die Füße der Buddies flimmern oder zerfallen beim Laufen mit höheren Bildraten nicht mehr.
- Die Knöpfe „Breit“ und „Strecken“ im Launcher (Einstellungen > Anzeige > Seitenverhältnis) waren vertauscht;
  jetzt wählt jeder, was draufsteht.

## 0.2.0 - 2026-10-31

Die Linux-Version ist neu und **experimentell**: Getestet wurde sie unter WSL (mit Mesas llvmpipe) und, als
derselbe Code, mit dem Vulkan-Treiber von Windows, aber noch nicht auf echter Linux-Hardware; Berichte mit
`teambuddies.log` sind willkommen. Die Windows-Version spielt genau wie 0.1.0.

### Neu
- Linux-Version (x86-64, glibc 2.35+): eine SDL3-Plattformschicht (Fenster, Vollbild, Ton, Tastatur, Controller,
  Dateidialog für die Disc, Absturz- und Hänger-Stacks im Log) in `runtime/sdl/`, gebaut mit `build.sh` (GCC oder
  Clang). Die C++-Laufzeit ist fest eingebunden, und `libSDL3.so.0` wird neben dem Spiel gefunden.
- Vulkan-Hardware-Renderer über SDL GPU: die Funktionen des Direct3D-11-Renderers (1x–8x, FXAA/MSAA/SSAA, xBR,
  HD-Text, Zwischenbilder, Auflösungswechsel im laufenden Spiel) mit denselben Shadern als SPIR-V. Ein Presenter
  übernimmt Seitenverhältnis, weiche Ausgabe und V-Sync (Mailbox, wenn V-Sync aus ist); ohne Vulkan läuft der
  Software-Renderer, und seine Bilder gehen trotzdem über die GPU, wenn eine da ist. Getestet mit Mesas llvmpipe
  unter Linux und auf einer NVIDIA-GPU (`build.bat sdl`): dieselben RAM-Fingerabdrücke wie mit Direct3D 11, und
  Screenshots, die sich nur in der Subpixel-Rundung, der MSAA-Kantenmischung und dem Mip-Filter der
  HD-Buchstaben unterscheiden.
- Online-Spiel unter Linux: `netplay.cpp` läuft auf POSIX-Sockets; die Portfreigabe am Router ist ein kleiner
  UPnP-IGD-Client (SSDP-Suche, SOAP `AddPortMapping`, Lease-Ausweichweg für IGD 2, Entfernen am Ende, Zeitlimits
  und Größengrenzen bei jedem Schritt); F9 fragt Host / Join mit Meldungsfenstern und die Adresse mit `zenity`
  oder `kdialog` ab und startet das Spiel dann in der Sitzung neu; Esc gibt beim Verbinden auf.
- Tastatur- und Xbox-Tastenhinweise unter Linux, ohne GDI+ gezeichnet: dieselben Formen und ein kleines, fettes
  Strich-Alphabet in der Größe der Buchstaben von Arial Black.
- `tools/package_linux.sh <version> <quell-url>`: `dist/TeamBuddies-<version>-linux-x86_64.tar.gz` aus einer
  festen Dateiliste; seine Zeile kommt in `dist/SHA256SUMS.txt` (die `package_release.ps1` jetzt auch behält,
  statt sie zu überschreiben).
- `runtime/shaders/gpu.hlsl` und `present.hlsl` sind die einzige Quelle der Shader beider Renderer;
  `tools/build_shaders.py` schreibt die HLSL-Includes für Direct3D 11 und das SPIR-V (DXC, mit den Regeln von
  HLSL 2018 wie bei FXC), wobei die Textur- und Konstanten-Slots jedes Shaders aus dem SPIR-V gelesen und geprüft
  werden.
- `build.bat sdl`: `build\TeamBuddiesSDL.exe`, ein Windows-Testbuild der Linux-Codepfade (wird nicht
  ausgeliefert).
- Test-Hooks: `TB_RAM_TRACE=von:bis` loggt in diesem Bereich bei jedem Vblank die Zyklenzahl und einen
  RAM-Fingerabdruck; `TB_UPNP_LOCATION=<url>` überspringt die UPnP-Suche (ein Ersatz-Gateway);
  `TB_ICON_DUMP=<datei.png>` speichert den Atlas der Tastenhinweise.

### Geändert
- Batching, CPU-Kopie des VRAM, schmutzige Kacheln und der HD-Buchstabenatlas des Hardware-Renderers liegen jetzt
  in `gpu_hw.h`, gemeinsam für das Direct3D-11- und das Vulkan-Backend; die Win32-Teile des Plattformcodes sind in
  `platform.cpp`, der Rest in `platform_common.cpp`, die Dateioperationen in `files.h`. Der Windows-Build liefert
  dieselben RAM-Fingerabdrücke und Screenshots wie 0.1.0 (Standard-, MSAA-, SSAA- und FXAA-Einstellungen geprüft;
  FXC kompiliert die verschobenen Shader zu identischem Bytecode).

### Behoben
- Direct3D 11: Ein Stapel mit mehr als 131.072 Vertices wurde mitten im Dreieck abgeschnitten; Zeichenaufrufe
  nehmen jetzt nur ganze Dreiecke.

## 0.1.0 - 2026-10-30

Erstes öffentliches Release. Es enthält keine Spieldaten: Du brauchst deine eigene USA-Disc (SLUS-00869). Alles
unten steckt darin; *Geändert* und *Behoben* halten die Entwicklung davor fest.

### Neu
- Statischer Recompiler für das Hauptprogramm und alle Code-Overlays (SYS, ENG, GAME, MNU, ROT, MPLR, TUTO).
- Native Laufzeit: HLE-Kernel (Events, Interrupt-Ketten, Speicherkartendateien), GTE, GPU, MDEC, SPU (ADPCM,
  ADSR, Hall), CD-ROM (CUE/BIN, XA-ADPCM, CD-DA), DMA, Timer.
- Direct3D-11-Renderer mit 1x–8x interner Auflösung, Breitbild-Hack, Echtfarben und Texturfilter;
  Software-Renderer als Rückfallebene.
- Win32-Fenster, Ton über XAudio2, Tastatureingabe, Einstellungen in `teambuddies.ini`, Hotkeys, Screenshots.
- Absturz-Handler: Unbehandelte Ausnahmen schreiben einen Stack mit Symbolen in `teambuddies.log` und zeigen eine
  Meldung.
- Watchdog: Hängt das Spiel 3 s, schreibt er den Stack des Hauptthreads ins Log.
- `log_level` 2: Status jede Sekunde (Tempo, Tonpegel, Interrupt-Zustand) und ein Konsolenfenster. Normale
  Builds laufen nur im Fenster (keine Konsole); die Logdatei ist auf 32 MB begrenzt.
- Bereit für ein öffentliches Repository und Release: `LICENSE` (GPL-3.0-or-later), `licenses/` (SDL3 zlib,
  Hyllians xBR-lv2 MIT), `.gitignore` (keine Build-Ausgabe, kein neu kompilierter Code, keine Disc-Dateien oder
  Abbilder, keine lokalen Werkzeuge) und `.gitattributes`. `tools\package_release.ps1 -Version x.y.z -SourceUrl
  <repo>` baut das portable `dist\TeamBuddies-x.y.z-win.zip` aus einer festen Dateiliste (Launcher, Spiel,
  `SDL3.dll`, `README.txt` mit Schnellstart und Rechtshinweis, `PLAYING.md`, `CHANGELOG.md`, Lizenzen) plus
  `SHA256SUMS.txt`; einen Build, der älter ist als seine Quellen, lehnt es ab. Getestet, indem das Zip allein
  entpackt und das Spiel von dort gestartet wurde. Die Programme nennen nur ihre `.pdb`-Datei (`/PDBALTPATH`),
  nicht den Ordner, in dem sie gebaut wurden. `extra_seeds.txt` enthält die zwei zur Laufzeit gefundenen
  Funktionen (`build\misses.txt`), so kompiliert ein frischer Checkout denselben Code.
- `frame_rate = 60` (F10, Grafik-Reiter des Launchers): Das Spielgeschehen, das das Spiel selbst mit 30 fps und
  einem festen Logikschritt pro Bild laufen lässt, wird mit 60 fps gezeigt, indem bei jedem zweiten Vblank ein
  Zwischenbild gezeichnet wird. Die Primitive jedes Bildes werden zwischen den Puffertauschen aufgezeichnet und
  denen des vorigen Bildes zugeordnet: zuerst die einmaligen (die auch die örtliche Bewegung liefern), dann
  gleiche in der Reihenfolge, in der das Spiel seine Pakete gebaut hat, dann die nächstbeste Passung;
  untexturierte Flächen müssen Form und Schattierung behalten, und übrige bewegen sich mit ihren Nachbarn, damit
  Objekte ganz bleiben. Zugeordnete Primitive werden auf halbem Weg, an Subpixel-Positionen, in ein eigenes Ziel
  neu gezeichnet. Nur Darstellung: Die RAM-Fingerabdrücke sind mit und ohne identisch (online sicher). Kostet
  einen Vblank (16,7 ms) Verzögerung; nur mit dem Hardware-Renderer; 8x bei 1080p läuft ungebremst noch mit über
  170 fps. Schnelle kleine Teile (Füße) können auf Zwischenbildern kleine Splitter zeigen.
- Freie Bildrate: `frame_rate = 120`, `144`, `165`, `240` (beliebig von 60 bis 500) oder `monitor`; das Menü
  Bildrate im Launcher listet sie mit der Bildwiederholrate des Monitors auf. Nach jedem Vblank wartet der
  Emulator, und in dieser Zeit werden so viele Bilder gezeigt, wie die Grenze erlaubt, jedes passend gemischt für
  den Moment, in dem es den Bildschirm erreicht. Ohne V-Sync werden die Bilder zeitlich über die Vblanks verteilt,
  so gleichen sich Raten aus, die 60 nicht teilen; mit V-Sync gibt der Monitor den Takt vor, höchstens seine
  Bildwiederholrate. Mit V-Sync läuft das Bild eine Bildwiederholung später, und das vorvorige Bild bleibt
  erhalten, so hat ein Bild direkt nach einem Vblank noch Bilder auf beiden Seiten. In Echtzeit gemessen auf einem
  144-Hz-Laptop (GTX 1650): `monitor` + V-Sync 143–145 Bilder/s, 1383 von 1440 genau eine Bildwiederholung
  auseinander; 120 + V-Sync 120; 144 und 240 ohne V-Sync 144 und 240. Das Spiel hält sein Tempo (59,8–60
  Vblanks/s), und die RAM-Fingerabdrücke stimmen genau mit der Original-Bildrate überein. Haarfeine Nähte in den
  Modellen des Spiels selbst (bei 4x auch ohne als Punkte zu sehen) können auf manchen Zwischenbildern als feine
  Linie auftauchen.
- Die Swap-Chain hat drei Puffer: Wartet ein Bild auf die nächste Bildwiederholung, bremst die GPU das eigene
  Zeichnen des Emulators nicht mehr aus.
- Kantenglättung (`anti_aliasing`, F1, Grafik-Reiter des Launchers): FXAA über das Bild in interner Auflösung;
  MSAA 2x/4x/8x rendert das hochskalierte VRAM mit Multisampling (Polygonkanten; HUD und Text bleiben scharf);
  SSAA 2x/4x/8x schattiert jedes Sample, so werden auch Texturen und durchsichtige Kanten geglättet. Das
  VRAM mit Multisampling wird pro 32x32-Kachel in die Kopie gemittelt, die Texturen, Rücklesungen und der
  Bildschirm nutzen; VRAM-Kopien hinein werden gezeichnet, und Zwischenbilder kopieren und lösen es Sample für
  Sample auf. Texturkoordinaten werden am Schwerpunkt der bedeckten Samples genommen, was auch die Flecken
  entfernt, die das Original an manchen Polygonnähten zeigt. Die Samples sind begrenzt, damit das VRAM unter
  512 MB bleibt (bei 8x Auflösung: 4), und sinken auf GPUs, die weniger anbieten. Die RAM-Fingerabdrücke sind in
  jedem Modus identisch. Randlos in 1080p, `monitor` + V-Sync auf einem Laptop mit GTX 1650: 4x Auflösung 141–144
  Bilder/s ohne AA, 139–143 mit MSAA 4x, 118–123 mit SSAA 8x; 8x Auflösung mit MSAA 123–128; das Spiel hält in
  allen 60 Vblanks/s.
- Texturfilter `xbr` (`texture_filtering = off | bilinear | xbr`, F7 schaltet durch, Grafik-Reiter des
  Launchers; `true`/`false` aus älteren Ini-Dateien wird weiter gelesen): Hyllians xBR-lv2 zeichnet Texturen,
  Sprites und Buchstaben bei jeder Vergrößerung mit glatten, harten Kanten statt mit Blöcken oder Unschärfe neu.
  Jedes Primitiv trägt den Rahmen der Texel mit, die es nutzt, so liest keiner der Filter darüber hinaus (kein
  Überlaufen vom nächsten Buchstaben oder Bild auf der Seite). Texel, deren seitliche Nachbarn alle gleich sind,
  kommen nach 5 statt 21 Lesezugriffen unverändert zurück: dasselbe Bild, 1,5-mal so schnell. Laptop mit GTX 1650,
  1080p, MSAA 4x, Grenze bei 240 fps: 190–197 Bilder/s bei 4x Auflösung, etwa 80 bei 6x; 8x ist mehr, als diese
  GPU zeichnen kann (das Spiel wird langsamer).
- HD-Text (`hd_text`, standardmäßig an; im Grafik-Reiter des Launchers, der jetzt sieben Zeilen hat): Die
  Buchstaben des Spiels und die Zahlen des Kampf-HUDs (Countdown, Munition, Gesundheit) werden aus glatten
  Rekonstruktionen bei 12x neu gezeichnet statt als hochskalierte Blöcke, Unschärfe oder xBR-Treppen. Sechs
  Schriften (Menü- und Briefing-Text mit 8, 12 und 16 Texeln Höhe, die umrandeten Beschriftungen der Parkkarte,
  die Ziffern des HUDs mit 18 und 10 Texeln) werden pro Sprite an einem Hash ihrer Palettenindizes erkannt
  (`runtime/glyph_hashes.inc`, nur Hashes), egal wo sie im VRAM liegen und in welcher Palette, die zwischen zwei
  Farben schattiert; andere Buchstaben, etwa die rot-gelben Titel der Parkkarte, behalten den Texturfilter. Die
  GPU rekonstruiert einen Buchstaben, wenn er zum ersten Mal gezeichnet wird (ohne CPU-Kosten oder Ruckler):
  Deckung aus der Helligkeit der Palette, Catmull-Rom-Interpolation, die Kante des Buchstabens bei halber Deckung
  und ein gleichmäßiger dunkler Rand; umrandete Buchstaben und Ziffern bekommen ihren Umriss als den glatten
  Buchstaben, gewachsen um eine Scheibe in der Originalbreite (1 oder 2 Texel), Innenräume bleiben durchsichtig.
  Die Zellen kommen in einen 4096x4096-Atlas mit Mip-Stufen (43 MB). Die Originalpalette und die Vertexfarbe
  färben ihn weiter, so funktionieren Überblendungen und Tönungen. Zwischenbilder zeichnen dieselben Buchstaben;
  die RAM-Fingerabdrücke sind mit und ohne identisch (vom Menü bis zum Kampf).
- Eine interne Auflösung über der des Fensters wird heruntergemittelt (Flächenfilter) statt abgetastet, so wirkt
  sie als Supersampling; vorher wurde jedes 2. oder 3. Pixel übersprungen. V-Sync ist in den Anzeige-Reiter des
  Launchers umgezogen.
- `TeamBuddiesLauncher.exe`: Launcher im Material-3-Stil (Direct2D/DirectWrite, keine neuen Abhängigkeiten) mit
  Spielen, Einstellungen (Reiter Grafik, Anzeige, Spiel, Steuerung, Zurücksetzen pro Reiter) und Patch-Notes
  (diese Datei, eingebettet). Die Spielseite zeigt die Disc (auf SLUS-00869 geprüft), angeschlossene Controller
  und Spielstände (öffnet den Ordner savedata), dazu die Tastatur- und Spieltasten. Einstellungen werden bei jeder
  Änderung atomar geschrieben; der Launcher verschwindet, während das Spiel läuft, kommt zurück, wenn es endet,
  und liest dann die Ini neu.
- Anzeigemodi: Fenster, randlos, exklusives Vollbild (`display`; der alte Schlüssel `fullscreen` wird weiter
  gelesen).
- Seitenverhältnis `wide` (füllt die Form des Fensters; der Breitbild-Hack folgt ihm, offline) und `pixels`
  (ganzzahlige Skalierung); F6 schaltet durch alle fünf.
- `skip_intro`: Start wird automatisch durch Logos, Introfilme und Titel getippt, so öffnet das Spiel direkt im
  Hauptmenü.
- Schalter `vibration` für das Rumpeln des Controllers.
- Spielstände als Dateien: `savedata\SLUS-00869\<name des spielstands>.bin` enthält die rohen Blöcke jedes
  Spielstands (Karte 2 in `card2\`). Das Spiel sieht eine daraus zusammengesetzte Speicherkarte; geänderte
  Spielstände werden eine halbe Sekunde, nachdem das Spiel aufhört zu schreiben, und beim Beenden
  zurückgeschrieben, die vorige Fassung bleibt in `backup\`. Alte `.mcd`-Karten werden beim ersten Start
  aufgeteilt und als `.mcd.migrated` behalten; eine, die sich nicht lesen lässt, wird wie vorher benutzt.
- App-Symbol (eine Kiste) für Spiel und Launcher; `tools\make_icon.ps1` zeichnet es.
- Weitere Schalter nur für Tests ohne Aufsicht: `TB_TURBO=n` spult bis Vblank n vor und läuft dann in Echtzeit,
  `TB_SHOT_VBLANK` nimmt aufeinanderfolgende Bilder auf (auch Zwischenbilder), `TB_PACE_LOG` loggt das Timing der
  Bildausgabe. Eingaben per Skript ersetzen einen angeschlossenen Controller, statt dazuzukommen (Stick-Drift
  machte Läufe unterschiedlich). `TB_HIDDEN` läuft ohne Fenster, Konsole, Ton oder Fehlerfenster mit niedriger
  CPU- und GPU-Priorität, so stören Tests niemanden, der den PC gerade benutzt; `TB_KEYS="6400=F1"` drückt
  Hotkeys bei bestimmten Bildern. `TB_RAM_DUMP` schreibt Haupt-RAM und rohes VRAM bei einem Vblank;
  `tools/glyph_hashes.py` baut den HD-Text-Katalog aus vier solchen Dumps. `TB_GPU_TRACE` loggt Aufruf-Stacks bei
  Puffertauschen und Vblanks; `TB_POKE8` erzwingt ein RAM-Byte (zum Messen des Bildtakts: Das Spielgeschehen ist
  ein fester 30-Hz-Schritt).
- Online-Spiel für zwei Spieler (experimentell, in Arbeit): verzögerungsbasierter Lockstep über UDP, Peer to Peer
  (`--host` / `--join`, oder der F9-Dialog, der das Spiel verbunden neu startet). Der Handshake prüft Protokoll,
  Build und Disc; die Einstellungen des Hosts, die die Emulation ändern, und seine Speicherkarten gehen an den
  Client (nur im Speicher benutzt); Eingabeverzögerung aus dem gemessenen Ping; doppelt gesendete Eingabepakete
  verkraften Verluste; ein RAM-Fingerabdruck alle 120 Bilder erkennt Abweichungen; UPnP-Portfreigabe beim Host;
  Statusfenster mit Abbrechen beim Verbinden; ein verlorener Mitspieler beendet die Sitzung, und das Spiel geht
  offline weiter. Getestet mit zwei lokalen Instanzen: identisches RAM und pixelgleiche Bilder durch ein
  Splitscreen-Match für 2 Spieler, auch mit 20 % Paketverlust.
- Determinismus der Emulation geprüft: identische RAM-Fingerabdrücke über Läufe mit verschiedenen Auflösungen.
- Tastenhinweise folgen dem Eingabegerät: Menüs zeigen PlayStation-, Xbox- (A/B/X/Y, Menu) oder Tastatursymbole
  (Z/X/A/S, Enter) für das zuletzt benutzte Gerät; `button_icons` in der Ini kann einen Stil festlegen. Die
  Symbole des Spiels werden an einem Hash ihrer Texel erkannt und aus einem hochauflösenden Symbolatlas neu
  gezeichnet (GDI+ beim Start, mit Mip-Stufen), so bleiben sie bei jeder internen Auflösung scharf.
- `teambuddies.ini`: `button_icons`, `online_address`, `online_port`.
- Controller über SDL3 3.4: DualShock 4, DualSense, Switch Pro und andere neben Xbox-Pads, mit Hot-Plugging und
  Rumpeln. Ersetzt die reine XInput-Eingabe.
- Umgebungsvariablen nur für Tests ohne Aufsicht: `TB_INPUT`, `TB_INPUT2` (Pads per Skript), `TB_FRAMES`,
  `TB_SHOT_EVERY`, `TB_SHOT_AT`, `TB_SHOT_DIR`, `TB_INI`, `TB_CARD_DIR`, `TB_TURBO`, `TB_WATCH`, `TB_LOG`,
  `TB_NET_LOSS`, `TB_NET_DESYNC`, `TB_VRAM_DUMP`, `TB_GPU_TRACE` (loggt auch untexturierte Primitive, Füllungen,
  VRAM-Kopien und -Übertragungen, Anzeigestart und Maskenzustand).

### Geändert
- `README.md` ist eine kurze Startseite (Download, Funktionen, Einstieg, Rechtshinweis, Lizenz); Einstellungen,
  Steuerung und Online-Spiel sind nach `docs/PLAYING.md` umgezogen, Bauen und Tests nach `docs/BUILDING.md`, die
  Danksagungen nach `docs/CREDITS.md`.
- `teambuddies.ini` wird erst in eine temporäre Datei geschrieben und dann ausgetauscht, so kann sie nicht halb
  geschrieben zurückbleiben.
- Der Einstellungscode liegt jetzt in `runtime/settings.cpp`, gemeinsam für Spiel und Launcher; Werte werden beim
  Laden auf ihren Bereich begrenzt.
- Spielstände sind von `memcards\cardN.mcd` nach `savedata\SLUS-00869\` umgezogen (siehe Neu).

### Behoben
- Der Texturfilter verschmierte den Text des Spiels: Seine Buchstaben und Ziffern sind 8x8-Sprites, achtfach
  vergrößert und gemischt. Sprites unter 32 Texeln Breite oder Höhe werden nicht mehr gefiltert, so bleiben Text
  und HUD-Zahlen scharf; 3D-Texturen und größere 2D-Bilder (die 192x80-Bilder des Hauptmenüs) werden weiter
  geglättet.
- `build.bat` scheitert nach dem Linken nicht mehr, wenn `SDL3.dll` in Benutzung ist (Launcher oder Spiel offen):
  Sie wird nur kopiert, wenn sie neuer ist.
- Das Log ruft `OutputDebugString` ohne Debugger nicht mehr auf: Lauschte ein anderes Programm auf
  Debug-Ausgaben (gesehen, während Valorant lief), konnte jede Logzeile das Spiel sekundenlang aufhalten.
- Hardware-Renderer: Menüs, die über den vorigen Bildschirm gezeichnet werden (etwa OPTIONS über dem Hauptmenü),
  und fehlende flach schattierte Formen wie die Lautstärkebalken. Das Zurücksetzen der GPU nullte den
  Zeichenzustand, und das markierte jedes untexturierte Primitiv (auch das Löschen des ganzen Bildschirms durch
  das Spiel) als Tastensymbol, das der Shader dann verwarf. Ein Rückschritt durch das Ersetzen der Tastenhinweise.
- Einfrieren oder Datenmüll nach dem Missions-Briefing („GET READY“) beim Betreten eines Levels: Handgeschriebener
  Assembler im 3D-Renderer springt in den Epilog seines Aufrufers und kehrt zwei Ebenen auf einmal zurück. Der
  Recompiler erkennt jetzt Funktionen, die `ra` wiederherstellen, ohne es zu sichern, markiert solche
  nicht-lokalen Rücksprünge, und jede Aufrufstelle wickelt bis zur passenden Ebene ab (auch im Rückfall auf den
  Interpreter).
- Spielstände auf der Speicherkarte wurden nicht erkannt: Nicht blockierendes (`0x8000`) `read`/`write` der Karte
  gibt jetzt 0 zurück wie der echte Kernel; das Spiel lief in einer Schleife über die Byteanzahl und überschrieb
  den Anfang der geladenen Daten.
- Der Ton verstummte für immer, wenn das Ausgabegerät abgesteckt wurde oder sich das Standardgerät änderte; die
  Ausgabe wird jetzt von selbst neu geöffnet (auch wenn beim Start kein Gerät da war).
- Ein Verlust des Grafikgeräts (Treiber-Reset) zeigt jetzt eine Meldung statt eines eingefrorenen Fensters.
- Laptops mit Hybridgrafik: Die dedizierte GPU wird bevorzugt (DXGI-Hochleistungsadapter, Exporte für Optimus
  und PowerXpress).
- Minimiertes Fenster: Das Spiel läuft nicht mehr ungebremst mit eingefrorener Nachrichtenschleife.
- Hänger nach dem LOADING-Bildschirm: CD-Sektor-Interrupts werden jetzt gepuffert (bis zu 8 Sektoren), und
  CD-DMA kopiert nie über die Daten hinaus, die wirklich im Sektorpuffer warten.
- „Insert controller into controller port 1“: volle DualShock-Emulation auf SIO0 (digital/analog, Config-Modus,
  Rumpeln über XInput).
- CD-ROM-Interrupts waren beim Start nicht freigegeben; der CD-Daten-FIFO wurde durch eine wiederholte
  Leseanforderung zurückgesetzt.
- Bibliothekscode, der den Kernel über gepatchte A0/B0/C0-Tabellen aufruft.
