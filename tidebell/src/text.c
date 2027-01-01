/* Menus, tasks and names. (c) 2026 Pascal Papara, GPL v3 */
#include "game.h"
const char *const names[NPEOPLE] = { "Ilka", "Oda", "Bram", "Jory", "Senna", "Tove", "Pim", "Corvin" };
const char *const texts[NTEXT][2] = {
    [T_NEW] = { "New game", "Neues Spiel" }, [T_CONTINUE] = { "Continue", "Weiterspielen" }, [T_LANGUAGE] = { "Language: English", "Sprache: Deutsch" }, [T_HELP] = { "Controls", "Steuerung" },
    [T_BY] = { "A Dreamcast game by Pascal Papara", "A Dreamcast game by Pascal Papara" }, [T_SUB] = { "The island that lost its voice", "Die Insel, die ihre Stimme verlor" },
    [T_TALK] = { "A: talk to %s", "A: mit %s reden" }, [T_YES] = { "Yes", "Ja" }, [T_NO] = { "No", "Nein" }, [T_DAY] = { "Day %d", "Tag %d" },
    [T_BOOK] = { "Notebook", "Notizbuch" }, [T_WAIT] = { "Wait an hour", "Eine Stunde warten" }, [T_BACK] = { "Back to the island", "Zurück zur Insel" }, [T_TOTITLE] = { "Save and leave", "Speichern und beenden" },
    [T_EBB] = { "Low water", "Niedrigwasser" }, [T_FLOOD] = { "High water", "Hochwasser" }, [T_RISING] = { "Water rising", "Wasser steigt" }, [T_FALLING] = { "Water falling", "Wasser fällt" },
    [T_GLASS] = { "Sea glass: %d of 12", "Meerglas: %d von 12" }, [T_FOUND] = { "Sea glass found", "Meerglas gefunden" }, [T_CARRIED] = { "The tide has carried you ashore.", "Die Flut hat dich an Land getragen." },
    [T_POWER] = { "A: throw when the bar is full", "A: werfen, wenn der Balken voll ist" }, [T_HOP] = { "A: each time the stone touches the water", "A: jedes Mal, wenn der Stein aufs Wasser trifft" },
    [T_HOPS] = { "Hops: %d   Best: %d", "Hüpfer: %d   Rekord: %d" }, [T_AGAIN] = { "A: once more   B: stop", "A: noch einmal   B: aufhören" },
    [T_LISTEN] = { "Listen ...", "Hör zu ..." }, [T_PLAY] = { "Answer with A, B, X and Y", "Antworte mit A, B, X und Y" }, [T_ROUND] = { "Bell %d of 4", "Glocke %d von 4" },
    [T_DUELHELP] = { "X: strike high   A: strike low   B: parry   Stick: distance", "X: hoch schlagen   A: tief schlagen   B: abwehren   Stick: Abstand" },
    [T_WON] = { "Won!", "Gewonnen!" }, [T_LOST] = { "Defeated", "Besiegt" },
    [T_CONTROLS1] = { "Stick or D-pad: walk", "Stick oder Steuerkreuz: gehen" }, [T_CONTROLS2] = { "L and R: turn the camera", "L und R: Kamera drehen" }, [T_CONTROLS3] = { "A: talk, confirm   Hold B: run", "A: reden, bestätigen   B halten: laufen" },
    [T_CONTROLS4] = { "Y or START: notebook, wait, save", "Y oder START: Notizbuch, warten, speichern" }, [T_CONTROLS5] = { "People have their own daily round. Low water opens the way east.", "Alle haben ihren Tageslauf. Niedrigwasser öffnet den Weg nach Osten." },
    [T_END1] = { "At high water, the bell of the island rings again.", "Bei Hochwasser läutet die Glocke der Insel wieder." },
    [T_END2] = { "Far out, a lantern answers. Then a second one.", "Weit draußen antwortet eine Laterne. Dann eine zweite." },
    [T_END3] = { "Ilka stays one more day. And then another one.", "Ilka bleibt noch einen Tag. Und dann noch einen." }, [T_THANKS] = { "Thank you for playing.", "Danke fürs Spielen." } };
const char *const tasks[NSTAGE][2] = {
    { "Find Oda, who wrote the letter. She waits on the road to the square.", "Finde Oda, die den Brief schrieb. Sie wartet am Weg zum Platz." },
    { "Speak to Bram at the bell tower, on the hill in the north.", "Sprich mit Bram am Glockenturm auf dem Hügel im Norden." },
    { "Jory may have seen something. Mornings: meadow in the west. From noon to six: cove in the north-west.", "Jory hat vielleicht etwas gesehen. Morgens: Wiese im Westen. Von zwölf bis sechs: Bucht im Nordwesten." },
    { "The light went to the wreck in the east. The sandbank is dry from half past nine to half past two, day and night. Tove knows how to use a stave.", "Das Licht ging zum Wrack im Osten. Die Sandbank ist von halb zehn bis halb drei frei, tags und nachts. Tove kann mit dem Stab umgehen." },
    { "Win the clapper back from Corvin at the wreck.", "Hol den Klöppel von Corvin am Wrack zurück." },
    { "The clapper is found. Ask Senna for a rope. By day: rope walk in the east. In the evening: inn.", "Der Klöppel ist da. Bitte Senna um ein Seil. Tags: Seilerei im Osten. Abends: Gasthaus." },
    { "Bring clapper and rope to Bram at the tower.", "Bring Klöppel und Seil zu Bram am Turm." },
    { "The bell rings again. The island is yours to explore.", "Die Glocke läutet wieder. Die Insel steht dir offen." } };
