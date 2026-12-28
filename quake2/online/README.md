# Online: Treffpunkt und Server für Quake II und Kingpin

*[English below](#english)*

Damit sich Konsolen und PCs im Internet finden, braucht es **einen Treffpunkt**: einen Rechner mit fester Adresse, der die
offenen Spiele kennt. Er hilft auch, wenn ein Spieler hinter einem Router sitzt: Beide Router bekommen gleichzeitig einen Anstoß und lassen
einander herein. Das Spiel selbst läuft danach direkt zwischen den Spielern. Ein kleiner virtueller Server reicht.

Dieses Projekt betreibt im Moment **keinen** öffentlichen Treffpunkt. Ohne ihn geht das Spiel im eigenen Netz und über eine
eingegebene Adresse.

## Treffpunkt

`meet.py` braucht nur Python 3.8 oder neuer und den **UDP-Port 27900**:

```sh
python3 meet.py                    # nur die Liste
python3 meet.py --http 8080        # dazu eine Webseite mit den offenen Spielen und /games.json
```

Als Dienst: Dateien nach `/opt/meet` legen und als `/etc/systemd/system/meet.service` eintragen:

```ini
[Unit]
Description=Meeting point for Quake II and Kingpin
After=network-online.target

[Service]
ExecStart=/usr/bin/python3 /opt/meet/meet.py --http 8080
DynamicUser=yes
Restart=always

[Install]
WantedBy=multi-user.target
```

`systemctl enable --now meet`. In die Liste kommt ein Spiel erst, wenn es selbst geantwortet hat. Gespeichert wird nichts;
Adressen und Namen der Spieler sind aber in der Liste sichtbar.

## Den Treffpunkt auf die Disc bringen

`online.txt` mit einer Zeile `meet spiele.example.org` in den Zielordner legen, **bevor** der Creator die Disc macht. Er legt sie auf
die Disc und in den Ordner für den PC. Eine Zeile `server spiel.example.org` nimmt ein Spiel fest in die Liste auf. Soll die
Adresse für alle gelten, die den Creator benutzen, gehört sie in `tools/gdicreator/resources/quake2/online.txt`.

## Server ohne Bild

Im Ordner `Quake2_PC` oder `Kingpin_PC`, den der Creator anlegt (Linux, 64 Bit, ohne Bildschirm). **UDP-Port 27910** öffnen:

```sh
./quake2.x86_64  +set dedicated 1 +set deathmatch 1 +set public 1 +set hostname "Mein Server" +map demo1
./kingpin.x86_64 +set dedicated 1 +set deathmatch 1 +set public 1 +set port 27911 +set hostname "Mein Server" +map sr1
```

`public 1` meldet ihn beim Treffpunkt an. `status` und `quit` kann man eintippen. Weiter: `+set maxclients 8`, `+set fraglimit 20`,
`+set timelimit 15`, `+set password GEHEIM`. Auf dem Server liegen Daten der Demo: den Ordner nicht öffentlich anbieten.

## Wer mit wem

| | Dreamcast | PC-Programm von hier | andere Programme für Quake II |
|---|---|---|---|
| **Quake II** | ja | ja | ja, Protokoll 34, in den Leveln der Demo |
| **Kingpin** | ja | ja | nein, auch nicht mit dem Original |

Manche Router (jede Verbindung bekommt einen neuen Port, häufig im Mobilfunk) lassen sich nicht anstoßen. Dann hilft ein Server mit
offenem Port oder eine Portfreigabe für UDP 27910 bei dem, der das Spiel eröffnet.

Prüfen: `python3 -m pytest quake2/online/test_meet.py`.

## English

A **meeting point** lets consoles and PCs find each other on the internet and helps players behind routers. This project does not run a
public one at the moment; without it you can play in your own network or by entering an address.

- Meeting point: `python3 meet.py --http 8080` on a machine with a fixed address, UDP port 27900 open. The service file is above.
- Put `online.txt` with the line `meet games.example.org` into the output folder **before** the Disc Creator makes the disc. The PC folder
  gets it, too. `server play.example.org` always lists one game.
- Server without a picture: see the commands above, UDP port 27910 open. `+set public 1` announces it.
- Quake II plays together with other programs for Quake II (protocol 34) in the levels of the demo. Kingpin only plays with the programs
  from here, not with the original.
- Names and addresses of players are visible in the list. Some routers, often those of mobile networks, cannot be helped: use a server
  with an open port then.
