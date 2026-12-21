# Performance der PowerVR-Vorschau

Flycast 2.7, 16 MiB emulierter RAM, 640 × 480, Mesa llvmpipe, KOS und
SH-4 GCC 15.2.0. Die Zeit kommt aus der emulierten KOS-Uhr. Die Werte
beschreiben die Engine-Schleife in Flycast. Sie sagen weder aus, wie schnell
der Host emuliert, noch wie viele Bilder echte Hardware ausgibt.

| Szene | Verfahren | Bilder | FPS | Ø Bild ms | P95 ms | Maximum ms | Ø Renderbefehle ms |
|---|---|---:|---:|---:|---:|---:|---:|
| Menü | unverändert | 90 | 59,85 | 16,709 | 17,219 | 19,197 | 5,128 |
| Halle | Referenz | 180 | 59,85 | 16,709 | 16,699 | 19,197 | 8,528 |
| Halle | optimiert | 180 | 59,95 | 16,682 | 17,641 | 19,468 | 5,837 |
| Frachtbucht | Referenz | 180 | 59,76 | 16,733 | 17,669 | 19,184 | 6,740 |
| Frachtbucht | optimiert | 180 | 59,85 | 16,709 | 17,838 | 19,201 | 4,781 |

Jeder Durchlauf überspringt 15 Aufwärmbilder und misst 90 Bilder an der
Startposition. Die beiden Räume werden je zweimal mit umgekehrter Reihenfolge
verglichen. P95 ist der höhere der beiden Einzelwerte. Die Bildzeit umfasst
`common->Frame()` und die Menü- oder Raumdarstellung einschließlich Wartezeiten.
Die letzte Spalte misst die Zeit nach `pvr_wait_ready()` bis zur Rückkehr aus
der Darstellung, einschließlich möglicher Unterbrechungen. Sie erfasst keine
asynchrone GPU-Laufzeit. Ladezeiten und Raumwechsel sind ausgeschlossen.

Die neue Prüfung verwirft Dreiecke vollständig außerhalb einer gemeinsamen
Sichtfeldebene und überspringt Ebenen, vor denen alle drei Eckpunkte liegen.
Die Zeit für Renderbefehle sinkt um 31,6 % bzw. 29,1 %. Das schafft Zeit
innerhalb eines Bildes. Die Bildrate bleibt um 60 FPS und die P95-Werte
verbessern sich nicht. Für ein Aufwärmbild je Durchlauf stimmen die
Prüfsummen des Vertexstroms überein (Halle 1a9e427f, Bucht 69cb468f).
Bewegte Kameras, Gegner und vollständige Spielkarten sind nicht abgedeckt.

## Wiederholen

1. Beide Testräume gemäß README erzeugen und mit dem aktuellen Build und
   den lokalen Demo-Daten ins Disc-Image aufnehmen. Zusätzlich eine leere
   Datei `bench.flag` im Stammverzeichnis der Disc anlegen.
2. Ohne Controller-Eingaben starten. Unter Linux kann das vorhandene Skript
   die serielle Ausgabe speichern.
   ```sh
   FLYCAST=/pfad/zu/flycast scripts/test-flycast.sh --demo /pfad/test.gdi /tmp/bench.log
   python3 scripts/benchmark.py /tmp/bench.log
   ```
3. Die Auswertung erwartet genau eine vollständige Messreihe. Für den
   normalen Menüstart das Image ohne `bench.flag` erzeugen.
