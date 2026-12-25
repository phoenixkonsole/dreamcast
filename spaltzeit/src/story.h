// Orte und Texte von Kapitel 1. Die Orte stehen auch in tools/make_assets.py.
#pragma once
#include "vec.h"

namespace story {
constexpr Vec WRECK{226, 152}, RADIO{166, 232}, LOOKOUT{128, 330}, GORGE{300, 400}, RIFT{310, 455}, LAKE{300, 290};
constexpr float WRECK_YAW = 2.5f, WRECK_COS = -.8011f, WRECK_SIN = .5985f;
constexpr Vec START{219, 143}, RIFLE{221.5f, 147.5f}, SERGEANT{217, 155}, OPERATOR{167.5f, 233.5f};

enum Goal { WAKE, GET_RIFLE, FIND_OPERATOR, DEFEND, CLIMB, SIGNAL, REACH_RIFT, DONE };

struct Card { const char *text; };
constexpr Card INTRO[] = {
    {"Zentrales Hochland, Vietnam\nNovember 1968"},
    {"Fünf Mann auf dem Rückflug.\nKein Feindkontakt. Klarer Himmel."},
    {"Dann reißt die Luft auf.\nEin Spalt, hell wie ein Blitz,\nder nicht mehr aufhört."},
    {"Der Hubschrauber fällt hinein."},
};
constexpr Card OUTRO[] = {
    {"Hinter dem Spalt ist kein Lärm,\nkein Funkverkehr, kein Krieg."},
    {"Nur kalte Luft.\nUnd Schnee, wo keiner sein dürfte."},
    {"Der Weg nach Hause\nhat mehr als eine Tür."},
    {"SPALTZEIT\nEnde von Kapitel 1"},
};

constexpr const char *GOALS[] = {
    "", "Hol das Gewehr am Wrack", "Folge dem Pfad zum roten Rauch", "Verteidige Ruiz",
    "Bring das Funkgerät auf die Anhöhe", "Halte die Stellung, bis der Funk steht",
    "Erreiche den Spalt in der Schlucht", ""};

struct Line { const char *who, *text; };
constexpr Line WAKE_UP{"Sgt. Whitlock", "Brandt! Du lebst. Hol dein Gewehr, es liegt am Wrack."};
constexpr Line ARMED{"Sgt. Whitlock", "Ruiz ist mit dem Funkgerät los. Roter Rauch im Norden, das ist er."};
constexpr Line HERD{"Brandt", "Das sind keine Elefanten. Das ist … unmöglich."};
constexpr Line AMBUSH{"Ruiz", "Runter! Sie kommen aus den Farnen!"};
constexpr Line SAVED{"Ruiz", "Mein Bein ist hin. Nimm das Funkgerät, rauf auf die Anhöhe."};
constexpr Line TUNING{"Funkgerät", "… hier Falke Zwei … Datum prüfen … wir sehen zwei Monde …"};
constexpr Line FOUND{"Sgt. Whitlock", "Der Spalt! Er steht noch offen, in der Schlucht im Osten. Lauf!"};
constexpr Line HUNTED{"Brandt", "Etwas Großes. Ducken, in die Farne, leise bleiben."};
}
