"""English and German texts. (c) 2026 Pascal Papara. GPL v3.

The English text is the key: tr("Ready"). Starts in the language of the
system, German or else English.
"""

from __future__ import annotations

import os
import re
import subprocess
import sys

NAMES = {"en": "English", "de": "Deutsch"}
current = "en"

GERMAN = {
    # window
    "Doom 3, The Dark Mod and Serious Sam for Dreamcast": "Doom 3, The Dark Mod und Serious Sam für Dreamcast",
    "Makes a disc image from your own game data. The program finds out which game it is.":
        "Erstellt aus deinen eigenen Spieldaten ein Disc-Image. Welches Spiel es ist, erkennt das Programm.",
    # Serious Sam
    "The game data in {} is damaged.": "Die Spieldaten in {} sind beschädigt.",
    "This is Serious Sam: The Second Encounter. Only The First Encounter works.":
        "Das ist Serious Sam: The Second Encounter. Es geht nur The First Encounter.",
    "Converting textures, models and sounds": "Texturen, Modelle und Klänge umwandeln",
    "This does not fit on the disc. Please choose fewer maps.":
        "Das passt nicht auf die Disc. Bitte weniger Karten auswählen.",
    "Game data": "Spieldaten",
    "Output folder": "Zielordner",
    "Choose …": "Auswählen …",
    "Output": "Ausgabe",
    "GDI: for emulators and optical drive emulators (GDEMU, MODE)":
        "GDI: für Emulatoren und Laufwerksersatz (GDEMU, MODE)",
    "CDI: for burning to a CD-R (80 minutes)": "CDI: zum Brennen auf CD-R (80 Minuten)",
    "Separate CD tracks: for burning with cdrecord/wodim":
        "Einzelne CD-Tracks: zum Brennen mit cdrecord/wodim",
    "Keep intermediate files (makes the next run faster)":
        "Zwischendateien behalten (nächster Lauf geht schneller)",
    "Maps (none selected: all) or missions": "Karten (keine Auswahl: alle) oder Missionen",
    "Add mission …": "Mission hinzufügen …",
    "Missions of The Dark Mod": "Missionen für The Dark Mod",
    "Missions": "Missionen",
    "All files": "Alle Dateien",
    "Create image": "Image erstellen",
    "Cancel": "Abbrechen",
    "Ready": "Bereit",
    "Done": "Fertig",
    "Error": "Fehler",
    "Cancelled": "Abgebrochen",
    "Cancelling …": "Wird abgebrochen …",
    "Folder with the game data": "Ordner mit den Spieldaten",
    "Please choose the game data, an output folder and at least one output.":
        "Bitte Spieldaten, Zielordner und mindestens eine Ausgabe wählen.",
    "Only for you: the image contains game data.": "Nur für dich: Das Image enthält Spieldaten.",
    "Unexpected error: {}": "Unerwarteter Fehler: {}",
    "Please send the file {} from the output folder.": "Bitte schicke die Datei {} aus dem Zielordner.",
    "Cancel the build and quit?": "Erstellung abbrechen und beenden?",
    "Download the free Doom 3 demo …": "Kostenlose Doom-3-Demo herunterladen …",
    "Folder for the demo (1 GB of free space needed)": "Ordner für die Demo (1 GB freier Platz nötig)",
    "Licence of the demo": "Lizenz der Demo",
    "Download The Dark Mod (free) …": "The Dark Mod herunterladen (kostenlos) …",
    "Folder for The Dark Mod (2.5 GB of free space needed)": "Ordner für The Dark Mod (2,5 GB freier Platz nötig)",
    "Licence of The Dark Mod": "Lizenz von The Dark Mod",
    "Downloading The Dark Mod": "The Dark Mod herunterladen",
    "The Dark Mod could not be downloaded: {}": "The Dark Mod ließ sich nicht herunterladen: {}",
    "Accept": "Annehmen",
    "Decline": "Ablehnen",
    "Downloading the demo": "Demo herunterladen",
    "Downloading the demo from {}": "Demo wird geladen von {}",
    "Unpacking the demo": "Demo auspacken",
    "the checksum is wrong": "die Prüfsumme stimmt nicht",
    "the connection broke off": "die Verbindung ist abgebrochen",
    "The demo could not be downloaded: {}": "Die Demo ließ sich nicht herunterladen: {}",
    "Make a browser disc": "Browser-Disc erstellen",
    "Please choose an output folder and at least one output.": "Bitte Zielordner und mindestens eine Ausgabe wählen.",
    # Serious Sam's demo
    "Download the free Serious Sam demo …": "Kostenlose Serious-Sam-Demo laden …",
    "Folder for the demo (200 MB of free space needed)": "Ordner für die Demo (200 MB freier Platz nötig)",
    "There is something else in {}. Please choose another folder.":
        "In {} liegt schon etwas anderes. Bitte einen anderen Ordner wählen.",
    # Descent 3
    "Make a Descent 3 disc (free demo)": "Descent-3-Disc erstellen (kostenlose Demo)",
    "{} is missing in this folder.": "{} fehlt in diesem Ordner.",
    "This is not an archive of Descent 3.": "Das ist kein Archiv von Descent 3.",
    "This archive of Descent 3 is damaged.": "Dieses Archiv von Descent 3 ist beschädigt.",
    "Cannot convert {}": "{} lässt sich nicht umwandeln",
    # Return to Castle Wolfenstein
    "Make a Return to Castle Wolfenstein disc (free demo) …": "Return-to-Castle-Wolfenstein-Disc erstellen (kostenlose Demo) …",
    "This is the full version of Return to Castle Wolfenstein. Only the free demo works.":
        "Das ist die Vollversion von Return to Castle Wolfenstein. Es geht nur die kostenlose Demo.",
    # Command & Conquer: Renegade
    "Make a C&C Renegade disc (free demo) …": "C&C-Renegade-Disc erstellen (kostenlose Demo) …",
    "Only the free demo of Renegade for several players works, not another version.":
        "Es geht nur die kostenlose Mehrspieler-Demo von Renegade, keine andere Version.",
    # QRX OS One
    "Make a QRX OS One disc …": "QRX-OS-One-Disc erstellen …",
    "QRX OS One disc": "QRX-OS-One-Disc",
    "Programs for the disc. Files, folders and archives (.zip, .lha) go to the folders Windows, Amiga and Linux.":
        "Programme für die Disc. Dateien, Ordner und Archive (.zip, .lha) kommen in die Ordner Windows, Amiga und Linux.",
    "Program": "Programm",
    "Folder": "Ordner",
    "Add files …": "Dateien hinzufügen …",
    "Add folder …": "Ordner hinzufügen …",
    "Remove": "Entfernen",
    "Put into": "Nach",
    "Programs and archives": "Programme und Archive",
    "Folder with a program": "Ordner mit einem Programm",
    "Create disc": "Disc erstellen",
    "Close": "Schließen",
    "Reading the programs": "Programme lesen",
    "Only pass on images with software that you may pass on.":
        "Gib nur Images mit Software weiter, die du weitergeben darfst.",
    "{} has a password.": "{} hat ein Passwort.",
    "{} does not exist.": "{} gibt es nicht.",
    "{} could not be unpacked: {}": "{} ließ sich nicht entpacken: {}",
    "There is no file in {}.": "In {} ist keine Datei.",
    "There is no program for Windows, the Amiga or Linux in {}.":
        "In {} ist kein Programm für Windows, Amiga oder Linux.",
    "{} is {}, QRX OS One does not run it.": "{} ist {}, das startet QRX OS One nicht.",
    "a Windows program for another processor": "ein Windows-Programm für einen anderen Prozessor",
    "a 16-bit Windows program": "ein 16-Bit-Windows-Programm",
    "a DOS program": "ein DOS-Programm",
    "a program for PowerPC": "ein Programm für PowerPC",
    "a Linux program for another processor": "ein Linux-Programm für einen anderen Prozessor",
    "Warning: {}": "Achtung: {}",
    "QRX OS One is not part of this copy of the program.": "QRX OS One ist in dieser Ausgabe des Programms nicht dabei.",
    "The disc could not be made: {}": "Die Disc ließ sich nicht erstellen: {}",
    "make a disc with QRX OS One in this folder, no game data needed":
        "eine Disc mit QRX OS One in diesem Ordner erstellen, ohne Spieldaten",
    "program for the folder {} of the QRX disc: file, folder, .zip or .lha, can be repeated":
        "Programm für den Ordner {} der QRX-Disc: Datei, Ordner, .zip oder .lha, mehrfach möglich",
    "program for the QRX disc, the creator finds the system":
        "Programm für die QRX-Disc, das System wird erkannt",
    "commands QRX OS One runs at the start, separated by semicolons":
        "Befehle, die QRX OS One beim Start ausführt, durch Semikolon getrennt",
    # steps
    "Converting textures": "Texturen umwandeln",
    "Converting sounds": "Klänge umwandeln",
    "Converting maps, models and animations": "Karten, Modelle und Animationen umwandeln",
    "Computing the lighting of the maps": "Licht der Karten berechnen",
    "Packing game data": "Spieldaten packen",
    "Compiling game scripts": "Spielskripte übersetzen",
    "Writing {}": "{} schreiben",
    # messages
    "This is the BFG Edition. The original Doom 3 (pak000.pk4 …) or the demo (demo00.pk4) is needed.":
        "Das ist die BFG Edition. Gebraucht wird das ursprüngliche Doom 3 (pak000.pk4 …) oder die Demo (demo00.pk4).",
    "There is no game data in this folder (pak000.pk4, demo00.pk4, tdm_base01.pk4 or .gro files).":
        "In diesem Ordner sind keine Spieldaten (pak000.pk4, demo00.pk4, tdm_base01.pk4 oder .gro-Dateien).",
    "There is no mission in the folder fms of The Dark Mod. Please add one.":
        "Im Ordner fms von The Dark Mod ist keine Mission. Bitte eine hinzufügen.",
    "Missions need the data of The Dark Mod (tdm_base01.pk4).":
        "Missionen brauchen die Daten von The Dark Mod (tdm_base01.pk4).",
    "{} is not a mission of The Dark Mod.": "{} ist keine Mission für The Dark Mod.",
    "Warning:": "Achtung:",
    "Warning: the mission {} has an open area that is too large for the memory of the Dreamcast. "
    "It will probably not start.":
        "Achtung: Die Mission {} hat ein offenes Gebiet, das zu groß für den Speicher des Dreamcast ist. "
        "Sie startet wahrscheinlich nicht.",
    "Warning: {} asks for The Dark Mod {}. The port is based on 2.0, the mission may not work.":
        "Achtung: {} verlangt The Dark Mod {}. Der Port basiert auf 2.0, die Mission läuft vielleicht nicht.",
    "There is no map in the mission {}.": "In der Mission {} ist keine Karte.",
    "The game scripts could not be compiled (code {}):": "Die Spielskripte ließen sich nicht übersetzen (Code {}):",
    "The script function {} is left out: {}": "Die Skriptfunktion {} wird weggelassen: {}",
    "The map {} does not fit on a disc.": "Die Karte {} passt nicht auf eine Disc.",
    "None of the chosen maps is in the data.": "Keine der gewählten Karten ist in den Daten.",
    "Please choose an output folder outside the game data.":
        "Bitte einen Zielordner außerhalb der Spieldaten wählen.",
    "{} textures failed, for example {}": "{} Texturen fehlerhaft, zum Beispiel {}",
    "This is not an address of a web page: {}": "Das ist keine Adresse einer Webseite: {}",
    # command line
    "make a disc with the web browser in this folder, no game data needed":
        "eine Disc mit dem Webbrowser in diesem Ordner erstellen, ohne Spieldaten",
    "make a disc with the free demo of Descent 3 in this folder; downloads the demo unless GAMEDATA is its folder":
        "eine Disc mit der kostenlosen Demo von Descent 3 in diesem Ordner erstellen; lädt die Demo, wenn GAMEDATA "
        "nicht ihr Ordner ist",
    "make a disc with the free demo of Return to Castle Wolfenstein in this folder; downloads the demo unless GAMEDATA is its folder":
        "eine Disc mit der kostenlosen Demo von Return to Castle Wolfenstein in diesem Ordner erstellen; lädt die Demo, "
        "wenn GAMEDATA nicht ihr Ordner ist",
    "make a disc with the free demo of Command & Conquer: Renegade in this folder; downloads the demo unless GAMEDATA is its folder":
        "eine Disc mit der kostenlosen Demo von Command & Conquer: Renegade in diesem Ordner erstellen; lädt die Demo, "
        "wenn GAMEDATA nicht ihr Ordner ist",
    "home page of the browser": "Startseite des Browsers",
    "folder with pak000.pk4, demo00.pk4, tdm_base01.pk4 or the .gro files of Serious Sam":
        "Ordner mit pak000.pk4, demo00.pk4, tdm_base01.pk4 oder den .gro-Dateien von Serious Sam",
    "output folder": "Zielordner",
    "for emulators and optical drive emulators": "für Emulatoren und Laufwerksersatz",
    "for burning to a CD-R": "zum Brennen auf CD-R",
    "CD tracks for cdrecord/wodim": "CD-Tracks für cdrecord/wodim",
    "only these maps, separated by commas": "nur diese Karten, durch Komma getrennt",
    "file with a mission of The Dark Mod, can be repeated":
        "Datei mit einer Mission für The Dark Mod, mehrfach möglich",
    "download the free Doom 3 demo to this folder": "die kostenlose Doom-3-Demo in diesen Ordner laden",
    "download the free Serious Sam demo to this folder": "die kostenlose Serious-Sam-Demo in diesen Ordner laden",
    "download The Dark Mod 2.0, a free game, to this folder": "das kostenlose Spiel The Dark Mod 2.0 in diesen Ordner laden",
    "accept the licence of the download without asking": "die Lizenz des Downloads ohne Rückfrage annehmen",
    "Accept this licence? (yes/no)": "Diese Lizenz annehmen? (ja/nein)",
    "keep intermediate files": "Zwischendateien behalten",
    "language of the messages": "Sprache der Meldungen",
}

# the converter in tools/d3dc reports in German
CONVERTER = {
    "Kollision und Entities": "collision and entities", "Start in Segment": "start in segment",
    "Engine-Overlay in": "Engine files in", "animierte Modelle": "animated models", "vorkompilierte": "precompiled",
    "Animationen": "animations", "Materialien": "materials", "Kollision": "collision", "Dreiecke": "triangles",
    "Texturen": "textures", "Segmente": "segments", "Segment": "segment", "Modelle": "models", "größtes": "largest",
    "größte": "largest", "Portale": "portals", "Polygone": "polygons", "Skripte": "scripts", "bis": "up to",
    "Klänge": "sounds", "Minuten": "minutes", "werden von der Disc gespielt": "are played from the disc",
    "nicht lesbar": "not readable", "Achtung": "Warning",
    "zu wenig Speicher, es geht mit einem Prozess weiter": "too little memory, going on with one process", "zum Beispiel": "for example",
}
_words = re.compile(r"\b(" + "|".join(sorted(map(re.escape, CONVERTER), key=len, reverse=True)) + r")\b")


def tr(text: str, *values) -> str:
    if current == "de":
        text = GERMAN[text]
    return text.format(*values) if values else text


def converter_line(text: str) -> str:
    return text if current == "de" else _words.sub(lambda m: CONVERTER[m[0]], text)


def use(code: str):
    global current
    if code not in NAMES:
        raise ValueError(code)
    current = code


def system_language() -> str:
    try:
        if sys.platform == "win32":
            import ctypes
            return "de" if ctypes.windll.kernel32.GetUserDefaultUILanguage() & 0x3FF == 7 else "en"
        if sys.platform == "darwin":        # programs started from the Finder have no LANG
            out = subprocess.run(["defaults", "read", "-g", "AppleLanguages"], capture_output=True, text=True,
                                 timeout=5).stdout
            first = re.search(r"[a-z]{2}", out)
            return "de" if first and first[0] == "de" else "en"
    except (OSError, AttributeError, subprocess.SubprocessError):
        pass
    for name in ("LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"):
        if os.environ.get(name):
            return "de" if os.environ[name].lower().startswith("de") else "en"
    return "en"
