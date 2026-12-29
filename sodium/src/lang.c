/* Sodium Nights: words in the language of the player. What is drawn is looked up here, # stands for a number.
   (c) 2026 Pascal Papara, GPL v3 */
#include <stdint.h>
#include <string.h>
#include "lang.h"
int lang;
static const char *const table[][2] = {
    { "PRESS START", "START DRÜCKEN" }, { "# Pascal Papara  -  free software, GPL v#", "# Pascal Papara  -  freie Software, GPL v#" }, { "LOADING", "LÄDT" },
    { "NIGHTS", "NÄCHTE" }, { "QUICK RACE", "EINZELRENNEN" }, { "TWO PLAYERS", "ZWEI SPIELER" }, { "GARAGE", "GARAGE" }, { "OPTIONS", "OPTIONEN" },
    { "# races through the dark, for cash and names", "# Rennen durchs Dunkel, um Geld und Namen" }, { "Your car, your rules", "Dein Auto, deine Regeln" }, { "Side by side on one screen", "Seite an Seite auf einem Bild" }, { "Paint, parts and power", "Lack, Teile und Leistung" }, { "Language, sound, controls", "Sprache, Klang, Steuerung" },
    { "A choose    B back", "A wählen    B zurück" }, { "A choose", "A wählen" }, { "A change    B back", "A ändern    B zurück" }, { "left and right: change    A start    B back", "links, rechts: ändern    A starten    B zurück" }, { "A drive    Y garage    B back", "A fahren    Y Garage    B zurück" },
    { "left and right: car    A tune    B back", "links, rechts: Auto    A umbauen    B zurück" }, { "left and right: car    A buy    B back", "links, rechts: Auto    A kaufen    B zurück" }, { "left and right: change    A buy    B back", "links, rechts: ändern    A kaufen    B zurück" }, { "left and right: change    A take    B back", "links, rechts: ändern    A nehmen    B zurück" }, { "A again    B back", "A noch mal    B zurück" }, { "A next    B back", "A weiter    B zurück" },
    { "CIRCUIT", "RUNDKURS" }, { "KNOCKOUT", "KNOCKOUT" }, { "TIME TRIAL", "ZEITFAHREN" }, { "DRIFT", "DRIFT" }, { "DRAG", "DRAG" },
    { "CIRCUIT  #", "RUNDKURS  #" }, { "CIRCUIT  # laps", "RUNDKURS  # Runden" }, { "The last of each lap is out", "Der Letzte jeder Runde ist raus" }, { "First over the line", "Wer zuerst im Ziel ist" }, { "Against the clock", "Gegen die Uhr" }, { "Points for going sideways", "Punkte fürs Querfahren" }, { "Straight ahead, shift right", "Geradeaus, richtig schalten" },
    { "Track", "Strecke" }, { "Mode", "Art" }, { "Laps", "Runden" }, { "Direction", "Richtung" }, { "Traffic", "Verkehr" }, { "Rivals", "Gegner" }, { "Level", "Stufe" }, { "Car", "Auto" }, { "Car 2", "Auto 2" }, { "Music", "Musik" }, { "Song", "Lied" }, { "START", "START" }, { "normal", "normal" }, { "reverse", "rückwärts" }, { "off", "aus" }, { "on", "an" }, { "any", "alle" },
    { "easy", "leicht" }, { "hard", "schwer" }, { "Language", "Sprache" }, { "Effects", "Effekte" }, { "Gears", "Schaltung" }, { "Voice", "Ansagen" }, { "Blur", "Unschärfe" }, { "light", "leicht" }, { "full", "voll" }, { "automatic", "Automatik" }, { "manual", "von Hand" }, { "ENGLISH", "DEUTSCH" }, { "Camera", "Kamera" }, { "near", "nah" }, { "far", "weit" }, { "bumper", "Stoßstange" },
    { "Paint", "Lack" }, { "Vinyl", "Folie" }, { "Vinyl colour", "Folienfarbe" }, { "Body kit", "Anbauteile" }, { "Hood", "Haube" }, { "Spoiler", "Spoiler" }, { "Roof", "Dach" }, { "Rims", "Felgen" }, { "Neon", "Neon" }, { "Engine", "Motor" }, { "Turbo", "Turbo" }, { "Gearbox", "Getriebe" }, { "Tyres", "Reifen" }, { "Brakes", "Bremsen" }, { "Weight", "Gewicht" }, { "Nitrous", "Lachgas" },
    { "stock", "Serie" }, { "none", "keine" }, { "style #", "Form #" }, { "wide #", "breit #" }, { "level #", "Stufe #" }, { "wide body #", "Breitbau #" }, { "yours", "deins" }, { "top speed", "Spitze" }, { "# km/h", "# km/h" }, { "acceleration", "Beschleunigung" }, { "grip", "Haftung" }, { "Not enough cash", "Zu wenig Geld" }, { "CASH", "GELD" },
    { "CONTROLS", "STEUERUNG" }, { "Controls", "Tastenbelegung" }, { "Steering", "Lenkung" }, { "soft", "sanft" }, { "direct", "direkt" }, { "B back", "B zurück" }, { "Stick, left and right", "Stick, links und rechts" }, { "Up", "Hoch" }, { "Down", "Runter" }, { "steer", "lenken" }, { "throttle", "Gas" }, { "brake, backwards", "Bremse, rückwärts" }, { "nitrous", "Lachgas" }, { "handbrake, to slide", "Handbremse, zum Driften" }, { "gear up", "hochschalten" }, { "gear down", "zurückschalten" }, { "camera", "Kamera" }, { "look back", "zurückschauen" }, { "pause", "Pause" }, { "X and Y only with gears set to manual", "X und Y nur mit Schaltung von Hand" },
    { "PAUSE", "PAUSE" }, { "Go on", "Weiter" }, { "Again", "Noch mal" }, { "Leave", "Aufhören" },
    { "PLACE #", "PLATZ #" }, { "YOU WIN", "GEWONNEN" }, { "NIGHT PASSED", "NACHT GESCHAFFT" }, { "NOT TONIGHT", "HEUTE NICHT" }, { "FINISH", "ZIEL" }, { "RESULTS", "ERGEBNIS" }, { "You", "Du" }, { "Player #", "Spieler #" }, { "Rival #", "Gegner #" }, { "prize", "Preis" }, { "style", "Stil" }, { "goal", "Ziel" }, { "out", "raus" }, { "best lap", "beste Runde" }, { "place #", "Platz #" }, { "Win", "Gewinnen" }, { "Among the first two", "Unter den ersten zwei" },
    { "GO", "LOS" }, { "LAST LAP", "LETZTE RUNDE" }, { "BEST LAP", "BESTE RUNDE" }, { "PERFECT START", "PERFEKTER START" }, { "PERFECT SHIFT", "PERFEKT GESCHALTET" }, { "OVER REV", "ÜBERDREHT" }, { "WRONG WAY", "FALSCHE RICHTUNG" }, { "YOU ARE OUT", "DU BIST RAUS" }, { "# CARS LEFT", "NOCH # AUTOS" }, { "Hold the revs just below the red", "Drehzahl kurz vor Rot halten" },
    { "LAP #/#", "RUNDE #/#" }, { "STYLE", "STIL" }, { "SLIDE", "DRIFT" }, { "BIG SLIDE", "LANGER DRIFT" }, { "ENDLESS SLIDE", "ENDLOSER DRIFT" }, { "LAST SLIDE", "LETZTER DRIFT" }, { "AIR", "SPRUNG" }, { "BIG AIR", "WEITER SPRUNG" }, { "CLOSE CALL", "KNAPP VORBEI" }, { "CLOSE CALL, HEAD ON", "KNAPP, GEGENVERKEHR" }, { "SLIPSTREAM", "WINDSCHATTEN" }, { "CLEAN DRIVE", "SAUBER GEFAHREN" }, { "KM/H", "KM/H" },
    { "Controller # is missing", "Controller # fehlt" }, { "A second controller is needed", "Ein zweiter Controller fehlt" }, { "Choose your first car", "Wähle dein erstes Auto" }, { "LOCKED", "GESPERRT" }, { "done", "geschafft" },
    { "First Light", "Erstes Licht" }, { "Warm Tyres", "Warme Reifen" }, { "Quarter Past", "Viertel nach" }, { "Sideways", "Quer" }, { "Last Man Out", "Der Letzte geht" }, { "Clockwork", "Uhrwerk" }, { "Against the Grain", "Gegen den Strich" }, { "Long Straight", "Lange Gerade" }, { "Smoke Signals", "Rauchzeichen" }, { "Rush Hour", "Stoßzeit" }, { "No Mercy", "Keine Gnade" }, { "Sodium King", "König im Natriumlicht" },
};
#define NTABLE ((int)(sizeof table / sizeof *table))
#define NMORE 64
#define NHASH 512
static const char *more[NMORE][2]; static int nmore; static int16_t first[NHASH], after[NTABLE + NMORE]; static int ready;
static unsigned hash(const char *s) { unsigned h = 5381; while (*s) h = h * 33 + (uint8_t)*s++; return h % NHASH; }
static const char *const *entry(int i) { return i < NTABLE ? table[i] : (const char *const *)more[i - NTABLE]; }
static void enter(int i) { unsigned h = hash(entry(i)[0]); after[i] = first[h]; first[h] = i; }          /* the last one is found first */
static void prepare(void) { ready = 1; for (int i = 0; i < NHASH; i++) first[i] = -1; for (int i = 0; i < NTABLE; i++) enter(i); }
void lang_words(const char *p, unsigned bytes) {
    if (!bytes || p[bytes - 1]) return;
    if (!ready) prepare();
    const char *end = p + bytes;
    while (p < end && *p && nmore < NMORE) { const char *v = p + strlen(p) + 1; if (v >= end || !*v) return; more[nmore][0] = p; more[nmore][1] = v; enter(NTABLE + nmore++); p = v + strlen(v) + 1; }
}
static const char *find(const char *s) { for (int i = first[hash(s)]; i >= 0; i = after[i]) if (!strcmp(entry(i)[0], s)) return entry(i)[1]; return NULL; }
static int digit(char c) { return c >= '0' && c <= '9'; }
const char *word(const char *s) {
    if (lang == ENGLISH || !s) return s;
    if (!ready) prepare();
    const char *w = find(s); if (w) return w;
    static char ring[4][96]; static int turn; char key[80]; const char *num[8]; int len[8], n = 0, k = 0;
    for (const char *p = s; *p; ) {
        if (k >= (int)sizeof key - 1) return s;
        if (!digit(*p)) { key[k++] = *p++; continue; }
        if (n == 8) return s;
        num[n] = p; while (digit(*p)) p++;
        len[n] = (int)(p - num[n]); n++; key[k++] = '#';
    }
    key[k] = 0; if (!n || !(w = find(key))) return s;
    char *o = ring[turn = (turn + 1) & 3]; int m = 0; k = 0;
    for (; *w && m < 90; w++) {
        if (*w != '#') { o[m++] = *w; continue; }
        if (k < n && m + len[k] < 94) { memcpy(o + m, num[k], len[k]); m += len[k]; }
        k++;
    }
    o[m] = 0; return o;
}
