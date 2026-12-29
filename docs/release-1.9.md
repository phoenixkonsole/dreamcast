[English](#english) · [Deutsch](#deutsch)

Everything new since v1.8: a Sega Saturn emulator, two new games, split screen for Serious Sam, saved games for Medal of Honor, packages for the Mac again, and fixes for errors that would have stopped several games on a real console.

## English

### The creator on a Mac

- The window no longer freezes on a Mac. Version 1.8 had no packages for the Mac because of that; now there are two again, for Apple Silicon and Intel

### New: Sega Saturn

- An emulator that starts games of the Sega Saturn from your own disc image, **without a BIOS**. The creator reads CUE with BIN or WAV, CCD with IMG and ISO, and writes GDI, CDI or tracks for burning. Music tracks stay music tracks
- Both SH-2 processors are recompiled for the SH-4, polygons and screens are drawn by the PowerVR, voices are played by the AICA
- **Save states at any time**, three places, in memory or on an SD card (not tested with a real card); small ones on a memory card too. The state of a big game takes up to 2.6 MB, so only one of them fits in memory. What games save themselves goes to the memory card
- Three button layouts and one of your own, sharp or smooth picture, scan lines, in English and German
- **A disc for original Saturn CDs:** without a game the disc asks for one: open the lid, change the disc, close the lid. Whether the drive of a real Dreamcast goes along with it is not tested
- **Speed:** measured in Flycast with 16 MB, 38 of 39 programs run at 99 % or more in the middle. Heavy scenes drop: Athlete Kings holds full speed for 66 % of the time, Virtual-On 82 %, Die Hard Arcade 83 %, NiGHTS 85 %, and the film of Panzer Dragoon Saga runs at 83 %. Under load pictures are left out, at most three of four, and the two SH-2 get less clock, down to 69 %. A real console is probably slower. [The whole table](../saturn/README.md#stand) (German)
- Voices that modulate each other (FM) play plain, and the effects of the sound chip are missing. Playable demos, films of demo discs and homebrew were tried, no complete commercial game. Not tested on a real console, and nobody has checked the sound by ear yet

### New: Quake II and Kingpin

Two new games, each made from its demo. The creator downloads the demo and shows its licence first. The full versions do not work.

- **Quake II:** the three levels of the demo
- **Kingpin: Life of Crime:** a program of its own that reads the data of the PC demo and rebuilds the game. People may act differently from the original. **For adults only:** brutal violence and very coarse language
- **Up to four players on one console** with a split screen, against each other or together
- **Dreamcast and PC together:** next to the disc the creator makes the folder `Quake2_PC` or `Kingpin_PC` with the same game for Windows and Linux (64 bits). Quake II also plays with other programs for Quake II in the levels of the demo, tested with Yamagi Quake II. The original Kingpin cannot join
- **Network and internet:** a list of open games in the menu, or an address by hand. Finding games on the internet needs a meeting point; there is no public one yet. How to run one: [quake2/online/README.md](../quake2/online/README.md)
- **Music:** the demos have none, so there are three new pieces for each game, not the music of the originals
- Not tested: real Windows, two consoles together, the modem, the LAN adapter and the real internet. There is no PC program for macOS

### SPALTZEIT

- **The last chapter, "The Ring":** 3.5 billion years from now, on an artificial ring world after the sun has wiped out all life in the solar system. A civil war breaks out, then the aliens return. You hold three lines up to the great stairs for as long as you can
- The game is now complete, with a prologue and nine chapters

### Medal of Honor: Allied Assault

- **Save anywhere** in the pause menu, on a memory card (one saved game per card, 120 to about 220 blocks). At the start of the game, Y goes on from there. Near the end of the mission a saved game can be too large for a memory card
- **Checkpoints:** after a defeat, START goes back to the last one in about 2 seconds instead of loading everything again
- **The mission can be played to its end:** the third and fourth rocket launcher blow up now, and the memory lasts for the whole mission. Tested in Flycast with a test player that cannot die
- **Subtitles** in English when somebody speaks nearby, with a switch in the menu
- **Made for a real drive:** the mission loads in 37 seconds with an imitated drive; before, it had not finished after more than a minute
- Smoother from the village on, at 20 to 27 frames per second in the big fights at the end. The picture stops for about 1.7 seconds while the game saves

### Serious Sam

- **Split screen for two to four players**, one controller each: cooperative, scorematch and fragmatch, under Split screen in the title menu. With four players big fights are slow (8 to 10 pictures a second in the emulator). No network play
- The game now runs at the right speed when the picture rate is low, with one player too
- Sounds are no longer cut off at their end
- **Black screen at the start on real consoles fixed.** Found and tested in an emulator, not yet confirmed on a real console. If the game stops, a blue screen now shows why

### Command & Conquer: Renegade

- **Soldiers ride along:** every vehicle has as many seats as in the original. Carriers of the bots bring soldiers to the buildings of the other side; you can ride with them or drive bots there yourself
- Bots now really destroy buildings: in trial matches of six against six, almost half ended before the 20 minutes were up
- Speed, acceleration and steering of the vehicles come from the data of the original, and the guard tower and the obelisk have their blind spot at the foot

### Sodium Nights

- Signs, cones and barriers fall over when a car hits them, and you can drive onto the pavement where there is room
- Smoke, sparks, fire, leaves and cones of light, blur at high speed and spoken calls in English and German; blur and calls can be turned off
- With the PC demo of Need for Speed Underground come its effect pictures, city, road and drift sounds and turbos as well
- With the data of that demo, the city or a car sometimes did not load after many races. That is fixed
- About 60 frames per second in Flycast, about 45 with two players

### TORCS and Speed Dreams

- Cars keep their windows at a distance, and tracks fade in instead of popping up
- TORCS in Flycast: mostly 46 to 60 frames per second alone, 31 to 42 with four players. Heavy tracks are slower: Ruudskogen alone 29 to 45, and Ruudskogen, Alpine 2 and Forza with four players 22 to 34
- Speed Dreams in Flycast with eight cars: mostly 47 to 60 frames per second alone, 37 to 49 with two players and 29 to 39 with four; about 25 in the crowd at the start with four. The longer view costs a little speed compared with 1.8

### Doom 3

- **Full version:** the creator no longer stops with "'h' format requires -32768 <= number <= 32767". Very large beams and glowing surfaces were too long for the format of the maps. If a map still fails, the log now names it

### Medal of Honor and Spearhead

- Fixed an error that would have stopped a real console while a map loads, in 1.8 as well. Found and tested in an emulator, not confirmed on a real console

### Jedi Outcast and Jedi Academy

- Fixed errors that would have stopped a real console before the first picture, and again at the start of each level. Found and tested in an emulator, not confirmed on a real console

### Descent 3

- Fixed errors that would have stopped a real console while a level loads, and in network games. Found and tested in an emulator, not confirmed on a real console

### Browser

- Scripts that go through a text letter by letter no longer hang
- Fixed a possible stop on a real console when scripts draw pixels into a canvas. Found and tested in an emulator, not confirmed on a real console

### QRX OS

- Fixed an error that could have stopped a real console in Windows programs such as Doom 95 and WinQuake. Found and tested in an emulator, not confirmed on a real console

### Enemy Territory

- Fixed a read in every map that would probably have stopped a real console. Found and tested in an emulator, not confirmed on a real console

### Please note

- Tested in the emulator Flycast only, not on a real console
- All games and programs were checked for memory accesses that the emulator forgives and a real console does not. That finds this one kind of error, and only in the parts that ran in the check
- Make images of older versions again to get the changes

## Deutsch

### Der Creator auf dem Mac

- Das Fenster friert auf dem Mac nicht mehr ein. Version 1.8 hatte deshalb keine Pakete für den Mac; jetzt gibt es wieder zwei, für Apple Silicon und Intel

### Neu: Sega Saturn

- Ein Emulator, der Spiele des Sega Saturn von deinem eigenen Disc-Image startet, **ohne BIOS**. Der Creator liest CUE mit BIN oder WAV, CCD mit IMG und ISO und schreibt GDI, CDI oder Spuren zum Brennen. Musikspuren bleiben Musikspuren
- Beide SH-2-Prozessoren werden für den SH-4 übersetzt, Polygone und Ebenen zeichnet der PowerVR, Stimmen spielt der AICA
- **Spielstände zu jeder Zeit**, drei Plätze, im Speicher oder auf einer SD-Karte (nicht mit einer echten Karte geprüft), kleine auch auf der Memory Card. Der Stand eines großen Spiels braucht bis zu 2,6 MB, davon passt nur einer in den Speicher. Was die Spiele selbst sichern, landet auf der Memory Card
- Drei Tastenbelegungen und eine eigene, Bild scharf oder weich, Bildzeilen, auf Deutsch und Englisch
- **Eine Disc für originale Saturn-CDs:** Ohne Spiel fragt die Disc danach: Deckel auf, Disc wechseln, Deckel zu. Ob das Laufwerk einer echten Dreamcast dabei mitmacht, ist nicht geprüft
- **Tempo:** Gemessen in Flycast mit 16 MB laufen 38 von 39 Programmen im Mittel mit mindestens 99 %. In schweren Szenen wird es weniger: Athlete Kings hält volles Tempo in 66 % der Zeit, Virtual-On 82 %, Die Hard Arcade 83 %, NiGHTS 85 %, und der Film von Panzer Dragoon Saga läuft mit 83 %. Unter Last fallen Bilder aus, höchstens drei von vier, und die beiden SH-2 bekommen weniger Takt, bis hinunter auf 69 %. Eine echte Konsole ist vermutlich langsamer. [Die ganze Tabelle](../saturn/README.md#stand)
- Stimmen, die einander modulieren (FM), klingen vereinfacht, und die Effekte des Soundchips fehlen. Ausprobiert sind spielbare Demos, Filme von Demo-Discs und Homebrew, kein vollständiges Kaufspiel. Auf einer echten Konsole nicht getestet, und den Klang hat noch niemand mit den Ohren geprüft

### Neu: Quake II und Kingpin

Zwei neue Spiele, jeweils aus der Demo. Der Creator lädt die Demo und zeigt vorher ihre Lizenz. Die Vollversionen gehen nicht.

- **Quake II:** die drei Level der Demo
- **Kingpin: Life of Crime:** ein eigenes Programm, das die Daten der PC-Demo liest und das Spiel nachbildet. Die Leute können sich anders verhalten als im Original. **Nur für Erwachsene:** brutale Gewalt und sehr derbe Sprache
- **Bis zu vier Spieler an einer Konsole** mit geteiltem Bildschirm, gegeneinander oder zusammen
- **Dreamcast und PC zusammen:** Neben die Disc legt der Creator den Ordner `Quake2_PC` oder `Kingpin_PC` mit demselben Spiel für Windows und Linux (64 Bit). Quake II spielt auch mit anderen Programmen für Quake II in den Leveln der Demo, getestet mit Yamagi Quake II. Das originale Kingpin kann nicht mitspielen
- **Netz und Internet:** eine Liste der offenen Spiele im Menü oder eine Adresse von Hand. Um Spiele im Internet zu finden, braucht es einen Treffpunkt; einen öffentlichen gibt es noch nicht. Anleitung dafür: [quake2/online/README.md](../quake2/online/README.md)
- **Musik:** In den Demos ist keine, deshalb gibt es je Spiel drei neue Stücke, nicht die Musik der Originale
- Nicht getestet: echtes Windows, zwei Konsolen zusammen, Modem, LAN-Adapter und das wirkliche Internet. Für macOS gibt es kein PC-Programm

### SPALTZEIT

- **Das letzte Kapitel, „Der Ring“:** 3,5 Milliarden Jahre in der Zukunft, auf einem künstlichen Ringplaneten, nachdem die Sonne alles Leben im Sonnensystem ausgelöscht hat. Ein Bürgerkrieg bricht aus, dann kehren die Außerirdischen zurück. Du hältst drei Linien bis zur großen Treppe, so lange es geht
- Das Spiel ist damit vollständig, mit Vorspiel und neun Kapiteln

### Medal of Honor: Allied Assault

- **Speichern überall** im Pausenmenü, auf einer Memory Card (ein Spielstand je Karte, 120 bis etwa 220 Blöcke). Beim Start des Spiels geht es mit Y dort weiter. Gegen Ende der Mission kann ein Spielstand zu groß für eine Memory Card sein
- **Checkpoints:** Nach einer Niederlage führt START in etwa 2 Sekunden zum letzten zurück, statt alles neu zu laden
- **Die Mission lässt sich zu Ende spielen:** Der dritte und vierte Raketenwerfer explodieren jetzt, und der Speicher reicht für die ganze Mission. In Flycast getestet, mit unverwundbarem Testspieler
- **Untertitel** auf Englisch, wenn jemand in der Nähe spricht, im Menü abschaltbar
- **Für ein echtes Laufwerk gemacht:** Mit nachgeahmtem Laufwerk lädt die Mission in 37 Sekunden, vorher war sie nach über einer Minute nicht fertig
- Flüssiger ab dem Dorf, in den großen Kämpfen am Schluss mit 20 bis 27 Bildern pro Sekunde. Beim Speichern steht das Bild etwa 1,7 Sekunden

### Serious Sam

- **Geteilter Bildschirm für zwei bis vier Spieler**, je ein Controller: gemeinsam, nach Punkten oder nach Abschüssen, unter Split screen im Titelmenü. Zu viert sind große Kämpfe langsam (8 bis 10 Bilder je Sekunde im Emulator). Kein Netzwerkspiel
- Das Spiel läuft jetzt auch bei wenigen Bildern je Sekunde im richtigen Tempo, auch allein
- Geräusche werden am Ende nicht mehr abgeschnitten
- **Das schwarze Bild beim Start auf echten Konsolen ist behoben.** Im Emulator gefunden und geprüft, auf einer echten Konsole noch nicht bestätigt. Bleibt das Spiel stehen, zeigt ein blauer Bildschirm den Grund

### Command & Conquer: Renegade

- **Soldaten fahren mit:** Jedes Fahrzeug hat so viele Plätze wie im Original. Transporter der Bots bringen Soldaten zu den Gebäuden der Gegner; man kann mitfahren oder selbst Bots hinfahren
- Bots zerstören jetzt wirklich Gebäude: In Probespielen mit 6 gegen 6 endete knapp die Hälfte vor Ablauf der 20 Minuten
- Tempo, Beschleunigung und Lenkung der Fahrzeuge kommen aus den Daten des Originals, und Wachturm und Obelisk haben am Fuß ihren toten Winkel

### Sodium Nights

- Schilder, Hütchen und Absperrungen fallen um, wenn ein Auto sie trifft, und wo Platz ist, geht es über den Bordstein
- Rauch, Funken, Feuer, Blätter und Lichtkegel, Unschärfe bei hohem Tempo und Ansagen auf Deutsch und Englisch; Unschärfe und Ansagen lassen sich abschalten
- Mit der PC-Demo von Need for Speed Underground kommen auch ihre Effektbilder, Stadtgeräusche, Fahrbahn- und Driftgeräusche und Turbos mit
- Mit den Daten dieser Demo wurden nach vielen Rennen manchmal die Stadt oder ein Auto nicht geladen. Das ist behoben
- In Flycast rund 60 Bilder pro Sekunde, zu zweit etwa 45

### TORCS und Speed Dreams

- Autos behalten von Weitem ihre Fenster, und Strecken blenden ein, statt plötzlich aufzutauchen
- TORCS in Flycast: allein meist 46 bis 60 Bilder pro Sekunde, zu viert 31 bis 42. Aufwendige Strecken sind langsamer: Ruudskogen allein 29 bis 45, Ruudskogen, Alpine 2 und Forza zu viert 22 bis 34
- Speed Dreams in Flycast mit acht Autos: allein meist 47 bis 60 Bilder pro Sekunde, zu zweit 37 bis 49, zu viert 29 bis 39, zu viert im Gedränge am Start etwa 25. Die weitere Sicht kostet gegenüber 1.8 etwas Tempo

### Doom 3

- **Vollversion:** Der Creator bricht nicht mehr mit „'h' format requires -32768 <= number <= 32767“ ab. Sehr große Strahlen und Leuchtflächen waren zu lang für das Format der Karten. Sollte eine Karte trotzdem scheitern, nennt das Protokoll sie jetzt beim Namen

### Medal of Honor und Spearhead

- Ein Fehler ist behoben, der eine echte Konsole beim Laden einer Karte angehalten hätte, auch in 1.8. Im Emulator gefunden und geprüft, auf einer echten Konsole nicht bestätigt

### Jedi Outcast und Jedi Academy

- Fehler sind behoben, die eine echte Konsole schon vor dem ersten Bild angehalten hätten und noch einmal beim Start jedes Levels. Im Emulator gefunden und geprüft, auf einer echten Konsole nicht bestätigt

### Descent 3

- Fehler sind behoben, die eine echte Konsole beim Laden eines Levels und im Netzwerkspiel angehalten hätten. Im Emulator gefunden und geprüft, auf einer echten Konsole nicht bestätigt

### Browser

- Skripte, die einen Text Buchstabe für Buchstabe durchgehen, hängen nicht mehr
- Ein möglicher Stillstand auf einer echten Konsole ist behoben, wenn Skripte Pixel auf eine Zeichenfläche malen. Im Emulator gefunden und geprüft, auf einer echten Konsole nicht bestätigt

### QRX OS

- Ein Fehler ist behoben, der eine echte Konsole in Windows-Programmen wie Doom 95 und WinQuake anhalten konnte. Im Emulator gefunden und geprüft, auf einer echten Konsole nicht bestätigt

### Enemy Territory

- Ein Lesezugriff in jeder Karte ist behoben, der eine echte Konsole wahrscheinlich angehalten hätte. Im Emulator gefunden und geprüft, auf einer echten Konsole nicht bestätigt

### Bitte beachten

- Nur im Emulator Flycast getestet, nicht auf einer echten Konsole
- Alle Spiele und Programme wurden auf Speicherzugriffe geprüft, die der Emulator verzeiht und eine echte Konsole nicht. Das findet nur diese eine Art von Fehler und nur an den Stellen, die in der Prüfung liefen
- Images aus älteren Versionen neu erstellen, um die Änderungen zu bekommen
