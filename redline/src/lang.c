/* Redline Atlas: words in the language of the player. What is drawn is looked up here, # stands for a number.
   (c) 2026 Pascal Papara, GPL v3 */
#include <stdint.h>
#include <string.h>
#include "lang.h"
int lang;
static const char *const table[][2] = {
    { "PRESS START", "START DRÜCKEN" }, { "# Pascal Papara  -  free software, GPL v#", "# Pascal Papara  -  freie Software, GPL v#" },
    { "ROAD BOOK", "ROADBOOK" }, { "SINGLE RACE", "EINZELRENNEN" }, { "OPTIONS", "OPTIONEN" }, { "# events, prize money and a garage", "# Prüfungen, Preisgeld und eine Garage" },
    { "Any car, any track, five modes", "Jedes Auto, jede Strecke, fünf Arten" }, { "Language, sound, films, controls", "Sprache, Klang, Filme, Steuerung" },
    { "A choose    B back", "A wählen    B zurück" }, { "A choose    B back    up and down", "A wählen    B zurück    auf und ab" },
    { "A choose    B back    left and right: car    up and down: paint", "A wählen   B zurück   links, rechts: Auto   auf, ab: Lack" },
    { "A choose   B back   Y data sheet   left, right: car   up, down: paint", "A wählen   B zurück   Y Datenblatt   links, rechts: Auto   auf, ab: Lack" },
    { "B back    left and right: car", "B zurück    links und rechts: Auto" }, { "DATA SHEET", "DATENBLATT" },
    { "A change, or start    B back", "A ändern oder starten    B zurück" }, { "A change    B back", "A ändern    B zurück" },
    { "A drive    Y garage    B back    left and right: chapter", "A fahren    Y Garage    B zurück    links, rechts: Kapitel" },
    { "A choose or buy    Y paint    B back    left and right: car", "A wählen, kaufen   Y Lack   B zurück   links, rechts: Auto" },
    { "A buy    B back    left and right: car", "A kaufen    B zurück    links und rechts: Auto" }, { "A again     B back", "A noch mal     B zurück" },
    { "CHOOSE A TRACK", "STRECKE WÄHLEN" }, { "CHOOSE A CAR", "AUTO WÄHLEN" }, { "RACE", "RENNEN" }, { "GARAGE", "GARAGE" }, { "LOCKED", "GESPERRT" }, { "#  LOCKED", "#  ZU" },
    { "needs # points", "braucht # Punkte" }, { "you have #", "du hast #" }, { "PRIZE  #", "PREISGELD  #" }, { "choose a car first", "erst ein Auto wählen" }, { "Beat the lap time", "Unterbiete die Zeit" },
    { "traffic  ", "Verkehr  " }, { "heavy traffic  ", "viel Verkehr  " }, { "reverse  ", "rückwärts  " }, { "police", "Polizei" }, { "traffic  police", "Verkehr  Polizei" },
    { "heavy traffic  police", "viel Verkehr  Polizei" }, { "reverse  traffic  ", "rückwärts  Verkehr  " }, { "reverse  heavy traffic  ", "rückwärts  viel Verkehr  " },
    { "reverse  police", "rückwärts  Polizei" }, { "reverse  traffic  police", "rückwärts  Verkehr  Polizei" }, { "reverse  heavy traffic  police", "rückwärts  viel Verkehr  Polizei" },
    { "# laps, first three win", "# Runden, die ersten drei gewinnen" }, { "The last car of every lap is out", "Der Letzte jeder Runde scheidet aus" },
    { "Lap: gold #:#.#  bronze #:#.#", "Runde: Gold #:#.#  Bronze #:#.#" }, { "# laps free, # points for gold", "# Runden frei, # Punkte für Gold" },
    { "Stop # speeders, # s left for gold", "# Raser anhalten, # s Rest für Gold" },
    { "KNOCKOUT", "AUSSCHEIDUNG" }, { "TIME TRIAL", "ZEITFAHREN" }, { "GETAWAY", "FLUCHT" }, { "PATROL", "STREIFE" }, { "Six cars, first over the line wins", "Sechs Autos, der Erste im Ziel gewinnt" },
    { "Alone against the clock and your ghost", "Allein gegen die Uhr und deinen Geist" }, { "The police is after you. Stay free, earn points", "Die Polizei jagt dich. Bleib frei und sammle Punkte" },
    { "You are the police. Stop four speeders in time", "Du bist die Polizei. Halte vier Raser rechtzeitig an" },
    { "NONE", "KEINER" }, { "LIGHT", "LICHT" }, { "SOME", "WENIG" }, { "HEAVY", "VIEL" }, { "ENGINE", "MOTOR" }, { "TYRES", "REIFEN" }, { "GEARS", "GETRIEBE" },
    { "NO MEDAL", "KEINE MEDAILLE" }, { "BRONZE", "BRONZE" }, { "SILVER", "SILBER" }, { "GOLD", "GOLD" }, { "DAY", "TAG" }, { "DUSK", "ABEND" }, { "NIGHT", "NACHT" },
    { "TOP SPEED", "SPITZE" }, { "POWER", "LEISTUNG" }, { "GRIP", "HAFTUNG" }, { "ACCELERATION", "BESCHLEUNIGUNG" }, { "# of #", "# von #" }, { "PRICE", "PREIS" }, { "YOUR FIRST CAR", "DEIN ERSTES AUTO" },
    { "FREE", "GRATIS" }, { "YOUR CAR", "DEIN AUTO" }, { "DRIVE THIS ONE", "DIESES FAHREN" }, { "FULL", "VOLL" }, { "BEST LAP", "BESTE RUNDE" }, { "BEST LAP  #:#.#", "BESTE RUNDE  #:#.#" },
    { "BEST LAP  #:#.#   NEW RECORD", "BESTE RUNDE  #:#.#   REKORD" }, { "BEST  #:#.#", "BESTE  #:#.#" },
    { "FRONT WHEEL DRIVE   # GEARS", "FRONTANTRIEB   # GÄNGE" }, { "REAR WHEEL DRIVE   # GEARS", "HECKANTRIEB   # GÄNGE" }, { "FOUR WHEEL DRIVE   # GEARS", "ALLRAD   # GÄNGE" },
    { "WEATHER", "WETTER" }, { "DRY", "TROCKEN" }, { "RAIN", "REGEN" }, { "MIRROR", "SPIEGEL" }, { "FROM INSIDE", "VON INNEN" }, { "ALWAYS", "IMMER" }, { "MODE", "ART" }, { "LAPS", "RUNDEN" }, { "DIRECTION", "RICHTUNG" }, { "TRAFFIC", "VERKEHR" }, { "POLICE", "POLIZEI" }, { "MUSIC", "MUSIK" }, { "START", "START" }, { "REVERSE", "RÜCKWÄRTS" },
    { "FORWARD", "VORWÄRTS" }, { "ON", "AN" }, { "OFF", "AUS" }, { "YOU", "DU" }, { "AUTOMATIC", "AUTOMATISCH" }, { "LOADING", "LÄDT" },
    { "LANGUAGE", "SPRACHE" }, { "ENGLISH", "DEUTSCH" }, { "SPEECH", "STIMMEN" }, { "CO-DRIVER", "BEIFAHRER" }, { "MUSIC VOLUME", "MUSIK" }, { "SOUND VOLUME", "KLÄNGE" }, { "DIALS", "INSTRUMENTE" },
    { "OF THE GAME", "AUS DEM SPIEL" }, { "OUR OWN", "EIGENE" }, { "FILM", "FILM" }, { "NOT ON THIS DISC", "NICHT AUF DER DISC" },
    { "CAUGHT", "GEFASST" }, { "YOU GOT AWAY", "ENTKOMMEN" }, { "TIME IS UP", "ZEIT ABGELAUFEN" }, { "ROAD IS CLEAR", "STRASSE IST FREI" }, { "LICENCE GONE", "FÜHRERSCHEIN WEG" },
    { "KNOCKED OUT", "AUSGESCHIEDEN" }, { "YOU WIN", "GEWONNEN" }, { "FINISHED", "IM ZIEL" }, { "POINTS", "PUNKTE" }, { "STOPPED", "ANGEHALTEN" }, { "TIME", "ZEIT" }, { "TIME LEFT", "RESTZEIT" },
    { "LAP #", "RUNDE #" }, { "LAP #/#", "RUNDE #/#" }, { "LAP #  #:#.#", "RUNDE #  #:#.#" }, { "# CARS LEFT", "NOCH # AUTOS" }, { "CONTINUE", "WEITER" }, { "RESTART", "NEUSTART" }, { "MENU", "MENÜ" }, { "PAUSE", "PAUSE" },
    { "KEEP MOVING", "NICHT ANHALTEN" }, { "HELD  #", "GESTOPPT  #" }, { "TICKETS  #/#", "STRAFZETTEL  #/#" }, { "STOPPED #/#", "GESTOPPT #/#" }, { "WRONG WAY", "FALSCHE RICHTUNG" },
    { "RIVAL # IS OUT", "GEGNER # IST RAUS" }, { "YOU ARE OUT", "DU BIST RAUS" }, { "LAST LAP", "LETZTE RUNDE" }, { "GO", "LOS" }, { "CLOSE  +#", "KNAPP  +#" }, { "POLICE BEHIND YOU", "POLIZEI HINTER DIR" },
    { "MULTIPLAYER", "MEHRSPIELER" }, { "Two to four before one screen, racers and police", "Zwei bis vier vor einem Bildschirm, Raser und Polizei" }, { "WHO PLAYS", "WER SPIELT MIT" }, { "A join, ready   B back   up: side   left: car   Y paint", "A mitmachen, fertig   B zurück   hoch: Seite   links: Auto   Y Lack" },
    { "CONTROLLER #", "CONTROLLER #" }, { "CONTROLLER # IS MISSING", "CONTROLLER # FEHLT" }, { "NOT CONNECTED", "NICHT ANGESCHLOSSEN" }, { "PRESS A", "A DRÜCKEN" }, { "READY", "FERTIG" }, { "RACER", "RASER" }, { "PAINT #", "LACK #" }, { "RIVALS", "GEGNER" }, { "RIVAL", "GEGNER" }, { "PLAYERS", "SPIELER" }, { "PLAYER #", "SPIELER #" }, { "CHASE", "VERFOLGUNG" },
    { "Enough arrests before one is through", "Genug Festnahmen, bevor einer durch ist" }, { "First over the line wins", "Wer zuerst im Ziel ist, gewinnt" },
    { "THE POLICE WINS", "DIE POLIZEI GEWINNT" }, { "THE RACERS WIN", "DIE RASER GEWINNEN" }, { "PLAYER # WINS", "SPIELER # GEWINNT" }, { "A RIVAL WINS", "EIN GEGNER GEWINNT" }, { "CAUGHT #", "GEFASST #" }, { "ARRESTS  #", "FESTNAHMEN  #" }, { "ARREST # OF #", "FESTNAHME # VON #" }, { "ARRESTED", "FESTGENOMMEN" }, { "ANOTHER PATROL CAR", "ANDERE STREIFE" },
    { "SAFE FOR NOW", "ERST MAL SICHER" }, { "STAY FREE", "BLEIB FREI" }, { "YOU ARE THE POLICE", "DU BIST DIE POLIZEI" }, { "GET THROUGH", "KOMM DURCH" }, { "FIRST OVER THE LINE", "ALS ERSTER INS ZIEL" }, { "PLACE #", "PLATZ #" }, { "PLAYER # IS OUT", "SPIELER # IST RAUS" }, { "# s LEFT", "NOCH # s" }, { "TICKET #", "STRAFZETTEL #" }, { "TICKETS  #", "STRAFZETTEL  #" },
    { "TICKET # OF #", "STRAFZETTEL # VON #" }, { "ROAD BLOCK AHEAD", "STRASSENSPERRE" }, { "YOU LOST THEM  +#", "ABGEHÄNGT  +#" }, { "YOU LOST THEM", "ABGEHÄNGT" }, { "PATROL CAR OUT  +#", "STREIFE RAUS  +#" },
    { "STOPPED # OF #", "GESTOPPT # VON #" }, { "OUT OF TIME", "ZEIT ABGELAUFEN" }, { "FIRST LIGHT", "ERSTES LICHT" }, { "SUNDAY DRIVERS", "SONNTAGSFAHRER" }, { "AGAINST THE CLOCK", "GEGEN DIE UHR" },
    { "SHORT STRAW", "KÜRZERES ENDE" }, { "RADIO SILENCE", "FUNKSTILLE" }, { "FIRST RUN", "ERSTE FLUCHT" }, { "WRONG WAY ROUND", "FALSCH HERUM" }, { "ON DUTY", "IM DIENST" }, { "EVENING RUSH", "FEIERABEND" },
    { "BLUE LIGHT", "BLAULICHT" }, { "GHOST ROAD", "GEISTERSTRASSE" }, { "MUSICAL CHAIRS", "STUHLTANZ" }, { "NIGHT SHIFT", "NACHTSCHICHT" }, { "LONG WAY HOME", "WEITER HEIMWEG" }, { "NO WITNESSES", "KEINE ZEUGEN" },
    { "LAST CHAIR", "LETZTER STUHL" }, { "THIN AIR", "DÜNNE LUFT" }, { "RUSH HOUR", "STOSSZEIT" }, { "ALL UNITS", "ALLE WAGEN" }, { "ZERO TOLERANCE", "NULL TOLERANZ" }, { "THE CIRCLE CLOSES", "DER KREIS SCHLIESST SICH" },
    { "MIDNIGHT MAIL", "NACHTPOST" }, { "OUT OF THE ATLAS", "ÜBER DEN RAND" },
    { "DISPLACEMENT", "HUBRAUM" }, { "TORQUE", "DREHMOMENT" }, { "MAX REVS", "HÖCHSTDREHZAHL" }, { "WEIGHT", "GEWICHT" }, { "LENGTH", "LÄNGE" }, { "WIDTH", "BREITE" }, { "HEIGHT", "HÖHE" }, { "BRAKES", "BREMSEN" },
    { "GEARBOX", "GETRIEBE" },
    { "CONTROLS", "STEUERUNG" }, { "STEERING", "LENKUNG" }, { "NORMAL", "NORMAL" }, { "SOFT", "SANFT" }, { "DIRECT", "DIREKT" }, { "B back", "B zurück" }, { "STICK, LEFT AND RIGHT", "STICK, LINKS UND RECHTS" }, { "R OR A", "R ODER A" }, { "UP", "HOCH" }, { "DOWN", "RUNTER" }, { "STEER", "LENKEN" }, { "THROTTLE", "GAS" }, { "BRAKE, BACKWARDS", "BREMSE, RÜCKWÄRTS" },
    { "HANDBRAKE, TO SLIDE", "HANDBREMSE, ZUM DRIFTEN" }, { "LOOK BACK", "ZURÜCKSCHAUEN" }, { "CAMERA", "KAMERA" }, { "POLICE: SPIKES", "POLIZEI: NAGELSTREIFEN" }, { "POLICE: HELICOPTER", "POLIZEI: HUBSCHRAUBER" },
    { "SPIKES AHEAD", "NAGELSTREIFEN" }, { "TYRES GONE", "REIFEN PLATT" }, { "FLAT TYRES", "REIFEN PLATT" }, { "SPIKES HIT  +#", "NAGELSTREIFEN TRIFFT  +#" }, { "SPIKES ARE OUT", "NAGELSTREIFEN LIEGT" }, { "SPIKES  #", "NÄGEL  #" },
    { "LOOK OUT: BARREL", "ACHTUNG: FASS" }, { "SPIKES FROM ABOVE", "NÄGEL VON OBEN" }, { "BARREL HIT  +#", "FASS TRIFFT  +#" },
    { "HELICOPTER ABOVE YOU", "HUBSCHRAUBER ÜBER DIR" }, { "HELICOPTER IS COMING", "HUBSCHRAUBER KOMMT" }, { "HELICOPTER TURNS BACK", "HUBSCHRAUBER DREHT AB" }, { "HELICOPTER", "HUBSCHRAUBER" }, { "HELICOPTER  #", "HELI  #" },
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
