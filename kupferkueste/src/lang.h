/* Every text of the game: English (default), German, French. The name of the game stays.
   L(ID) is the text in the current language; UTF-8, letters must be in tools/make_assets.py. */
#ifndef KK_LANG_H
#define KK_LANG_H
enum { EN, DE, FR, NLANG };
#define TEXTS(X) \
    X(LANGUAGE, "Language: English", "Sprache: Deutsch", "Langue : Français") \
    X(FREE, "Free Ride", "Freie Fahrt", "Balade libre") \
    X(SPRINT, "Sprint", "Sprint", "Sprint") \
    X(HUNT, "Hunt", "Jagd", "Chasse") \
    X(TIME, "Time Trial", "Zeitfahren", "Contre-la-montre") \
    X(H_FREE, "Light column + Y starts a race", "Leuchtsäule + Y startet ein Rennen", "Colonne de lumière + Y : course") \
    X(H_SPRINT, "Finish first, gates give time", "Als Erster ins Ziel, Tore geben Zeit", "Finissez premier, portes : +temps") \
    X(H_HUNT, "Ram the rivals into the walls", "Ramme die Rivalen in die Wände", "Poussez vos rivaux dans les murs") \
    X(H_TIME, "Every gate gives time", "Jedes Tor gibt Zeit", "Chaque porte donne du temps") \
    X(CAR, "Car: %s", "Wagen: %s", "Voiture : %s") \
    X(CAR0, "Comet", "Komet", "Comète") X(CAR1, "Hammer", "Hammer", "Marteau") \
    X(CAR2, "Arrow", "Pfeil", "Flèche") X(CAR3, "Flea", "Floh", "Puce") \
    X(START, "A: Start", "A: Start", "A : Jouer") \
    X(WRECKED, "WRECKED", "TOTALSCHADEN", "ACCIDENT") \
    X(TAKEN, "KNOCKED OUT!", "ABGERÄUMT!", "ÉLIMINÉ !") \
    X(OF, "%d of %d", "%d von %d", "%d sur %d") \
    X(JUMP, "JUMP", "SPRUNG", "SAUT") X(SECONDS, "%.1f seconds", "%.1f Sekunden", "%.1f secondes") \
    X(GATE, "GATE", "TOR", "PORTE") X(PLUSTIME, "+Time", "+Zeit", "+Temps") \
    X(CLOSE, "CLOSE!", "KNAPP!", "DE JUSTESSE !") X(CRATE, "COPPER CRATE", "KUPFERKISTE", "CAISSE DE CUIVRE") \
    X(GO, "GO!", "LOS!", "PARTEZ !") \
    X(BOOSTING, "BOOST!", "BOOST!", "BOOST !") X(READY, "BOOST READY", "BOOST BEREIT", "BOOST PRÊT") \
    X(ONCOMING, "ONCOMING", "GEGENVERKEHR", "CONTRESENS") \
    X(OF6, "of 6", "von 6", "sur 6") X(GATES, "Gate %d/%d", "Tor %d/%d", "Porte %d/%d") X(CRATES, "Crates %d/%d", "Kisten %d/%d", "Caisses %d/%d") \
    X(STARTRACE, "Y: Start race", "Y: Rennen starten", "Y : Lancer la course") \
    X(PAUSE, "PAUSED", "PAUSE", "PAUSE") X(CONTINUE, "Continue", "Weiter", "Continuer") X(TOTITLE, "Title screen", "Zum Titel", "Écran titre") \
    X(WON, "YOU WIN!", "GEWONNEN!", "GAGNÉ !") X(BEATEN, "BEATEN", "GESCHLAGEN", "BATTU") X(TIMEUP, "TIME UP", "ZEIT VORBEI", "TEMPS ÉCOULÉ") \
    X(PLACE, "Place %d  -  %s", "Platz %d  -  %s", "Place %d  -  %s") X(AGAIN, "Try again", "Nochmal", "Rejouer")
enum {
#define X(id, e, d, f) L_##id,
    TEXTS(X)
#undef X
    NTEXT
};
extern const char *const texts[NTEXT][NLANG];
#define L(id) (texts[L_##id][g.lang])
#define LN(first, n) (texts[L_##first + (n)][g.lang])
#endif
