# Aufnahmen in Flycast

Die Werkzeuge, mit denen Demos auf der Dreamcast-Fassung gemessen, aufgenommen und angesehen werden. Sie arbeiten in einem Ordner
außerhalb des Repositorys. **Discs, Aufnahmen und Speicherabbilder gehören nie ins Repository.**

```sh
export LAB=/pfad/zum/arbeitsordner KOS_BASE=/pfad/zu/kallistios
mkdir -p $LAB/discs/conv $LAB/hx $LAB/gd; cp saturn/tests/dc/* $LAB/; ln -s $PWD $LAB/xd      # xd: die Fassung, die gebaut wird
cp scripts/flycast-flatpak.sh $LAB/flycast.sh
cd $LAB; for l in fast snd; do gcc -O2 -shared -fPIC -o $l.so $l.c -ldl; done
python3 -I xd/saturn/tests/dc/conv.py quelle.cue $LAB/discs/conv/NAME      # eine Disc umwandeln
```

| Werkzeug | Zweck |
|---|---|
| `recd.sh SEK NAME`, `es.sh SEK NAME…` | bauen und mit Ton aufnehmen (`recd/NAME`), bis zu drei zugleich |
| `sumr.py NAME…` | Tempo: Mittel, Anteil über 97 %, langsamstes Zehntel, gezeichnete Bilder, Takt |
| `st.py AUSGABE NAME…`, `fr.sh` | Bilder aus Aufnahmen |
| `pq.sh`: `pq NAME BILD KÜRZEL SEK` | Profil der 120 Bilder vor BILD, dazu die heißesten Blöcke des Spiels |
| `hs1.sh AUS NAME BILDER ABSTAND "TASTEN"` | Bilder der PC-Fassung (`hostr`: `build/saturn/host/host` nach `make -C saturn/tests`, dorthin kopiert), gut zum Finden der Tasten |
| `dis.sh NAME BILD VON BIS` | Programmstück aus dem Arbeitsspeicher |
| `jtd.sh 400` | Selbsttest der Recompiler |
| `play.sh` | die Tabelle der Tasten je Titel, gelesen von `keys.sh` |
| `split2.py QUELLE KÜRZEL` | zerlegt eine Demo-Disc in ihre Demos |

Volles Tempo sind 1000 ms (NTSC) oder 1200 ms (PAL) je 60 Bilder.
