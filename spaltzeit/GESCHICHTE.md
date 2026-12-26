# SPALTZEIT: die ganze Geschichte

Vorspiel und Kapitel 1 sind spielbar. Alles ab Kapitel 2 ist geplant. Der
Ablauf ist vorgegeben; Punkte unter „Vorschlag“ sind Ideen zur Umsetzung und
können sich ändern.

| # | Kapitel | Zeit | Neue Waffen | Gegner | Ausgang |
|---|---|---|---|---|---|
| 0 | Die Nacht (fertig) | Vietnam 1968 | M14, M60 | Soldaten, Fallen | Hubschrauber stürzt durch den Spalt |
| 1 | Die Bucht (fertig) | Zeit der Dinosaurier | – | Raptoren, großer Räuber | Spalt in der Schlucht |
| 2 | Die Pyramide | Zeit der Dinosaurier | Bogen | archaische Kultur, Hohepriester | Spalt auf der Pyramide |
| 3 | Das Eis | Mittelalter | Schwert, Schild, Axt, Speer, Armbrust | Heer des anderen Königs | Marsch nach Camelot |
| 4 | Camelot | Mittelalter | – | böser Magier und sein Heer | Merlin führt zum nächsten Spalt |
| 5 | Rauch und Musketen | Unabhängigkeitskrieg | Muskete, Bajonett, Kanone | Linieninfanterie | Spalt |
| 6 | Der Strand | Normandie, 6. Juni 1944 | M1 Garand, Thompson, Granaten | Wehrmacht | Spalt |
| 7 | Der letzte Tag | kurz vor dem Einschlag | Waffen der Fremden | Dinosaurier, Außerirdische | Flucht ins Mutterschiff, Sprung |
| 8 | Neonregen | Erde der Zukunft | Energiewaffen | Maschinen | Der 4. Weltkrieg bricht aus, Sprung |
| 9 | Der Ring | in 3,5 Milliarden Jahren | – | Bürgerkrieg, dann die Rückkehrer | kein Entkommen |

## Die Kapitel

**2 Die Pyramide.** Hinter der Schlucht lebt ein feindliches Volk zwischen den
Dinosauriern. Die Munition geht zu Ende, der erste Bogen kommt ins Spiel. Der
Hohepriester hütet auf der Spitze einer Pyramide einen zweiten Spalt. Er führt
ins Mittelalter. *Vorschlag:* Schleichen im Dorf, Aufstieg über die Stufen unter
Beschuss, Kampf mit dem Priester auf der Plattform. Das Volk wird frei erfunden
und keiner wirklichen Kultur nachgebaut.

**3 Das Eis.** Man landet mitten in einer Schlacht zweier Könige auf Eis und
Schnee und entscheidet sich für Artus. Nahkampf ist neu: zuschlagen, parieren,
Schild. *Vorschlag:* Das Eis bricht unter schweren Rittern.

**4 Camelot.** Ankunft am Hof, dann greift ein böser Magier die Burg an. Am Ende
hilft Merlin und bringt den Trupp zu einem weiteren Spalt.

**5 Rauch und Musketen.** Amerikanischer Unabhängigkeitskrieg. *Vorschlag:* Jeder
Schuss zählt, Nachladen dauert, Pulverdampf nimmt die Sicht.

**6 Der Strand.** Angriff auf die Normandie: Landungsboot, Strand, Bunker.

**7 Der letzte Tag.** Wieder bei den Dinosauriern, der Meteorit steht schon am
Himmel. Zugleich sind Außerirdische da: viele kleine, laute, feige Truppen mit
eigener Gestalt. Um zu überleben, muss man in ihr Mutterschiff. Der Einschlag ist
der Höhepunkt des Spiels: Blitz, Feuerball, Bodenwelle, Druckwelle, die den Wald
umlegt, glühender Auswurf, und das Schiff hebt davor ab. Mit ihm springt man in
die Zukunft.

**8 Neonregen.** Eine riesige, nasse, leuchtende Stadt voller Reklame. Dort
bricht der vierte Weltkrieg los, Maschinen gegen Menschen.

**9 Der Ring.** Die Sonne hat alles Leben im Sonnensystem ausgelöscht. Die Reste
der Menschheit leben auf einem künstlichen Ringplaneten; am Himmel steigt das
eigene Land auf. Ein Bürgerkrieg bricht aus. Dann kehren die Außerirdischen
zurück. Man verteidigt, so gut es geht, bis es aussichtslos ist. Die Menschen
werden versklavt oder an die Raubtiere der Fremden verfüttert. **Kein Happy
End.** *Vorschlag:* Die letzte Welle endet nicht; nur wie lange man durchhält,
liegt beim Spieler.

> GAME OVER
> This journey has an end

Vorbilder wie Halo, Blade Runner oder Cyberpunk 2077 geben nur die Stimmung
vor. Namen, Figuren und Formen sind eigene.

## Was die Technik dafür braucht

1. **Kapitel von der Disc laden.** Programm und Daten belegen heute rund 12 der
   16 MB, frei sind 0,24 MB Texturspeicher. Jedes Kapitel bekommt deshalb ein
   eigenes Datenpaket; geladen wird im Spalt. Das ist der erste Schritt, ohne
   ihn passt kein weiteres Kapitel.
2. **Speichern** auf der Memory Card, denn das Spiel wird lang.
3. **Waffen verallgemeinern:** Bogen (spannen, Fallkurve), Nahkampf, langsames
   Nachladen, Energiewaffen.
4. **Gegner verallgemeinern:** heute gibt es Schützen und Raubtiere. Dazu kommen
   Nahkämpfer, Bogenschützen, Anführer, Maschinen.
5. **Viele Figuren:** Für die Schlachten braucht es Bilder statt Modelle in der
   Ferne, wie schon bei den Pflanzen.

Köpfe für neue Figuren kommen aus `tools/import_heads.py`: Alter, Herkunft,
Bart und Gesichtsform sind je Kopf wenige Zeilen.
