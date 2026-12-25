/* Every text of the game: English (default), German, French. The name of the game and the signs in the city stay.
   L(ID) is the text in the current language; UTF-8, letters must be in tools/make_assets.py. */
#ifndef DD_LANG_H
#define DD_LANG_H
enum { EN, DE, FR, NLANG };
#define TEXTS(X) \
    X(LANGUAGE, "Language: English", "Sprache: Deutsch", "Langue : Français") \
    X(FREE, "Free Ride", "Freie Fahrt", "Balade libre") \
    X(SPRINT, "Sprint", "Sprint", "Sprint") \
    X(HUNT, "Hunt", "Jagd", "Chasse") \
    X(TIME, "Time Trial", "Zeitfahren", "Contre-la-montre") \
    X(H_FREE, "Nothing ever happens here. Go on, then.", "Hier passiert nie etwas. Na dann los.", "Ici, il ne se passe jamais rien.") \
    X(H_SPRINT, "Finish first, gates give time", "Als Erster ins Ziel, Tore geben Zeit", "Finissez premier, portes : +temps") \
    X(H_HUNT, "Ram the rivals into the walls", "Ramme die Rivalen in die Wände", "Poussez vos rivaux dans les murs") \
    X(H_TIME, "Every gate gives time", "Jedes Tor gibt Zeit", "Chaque porte donne du temps") \
    X(CAR, "Car: %s", "Wagen: %s", "Voiture : %s") \
    X(CAR0, "Memo", "Aktennotiz", "Mémo") X(CAR1, "Overtime", "Überstunde", "Heure sup") \
    X(CAR2, "Stapler", "Tacker", "Agrafeuse") X(CAR3, "Lunch Break", "Mittagspause", "Pause déjeuner") \
    X(START, "A: Start", "A: Start", "A : Jouer") \
    X(WRECKED, "WRECKED", "TOTALSCHADEN", "ACCIDENT") \
    X(TAKEN, "SIGNED OFF!", "ABGEHEFTET!", "CLASSÉ !") \
    X(OF, "%d of %d", "%d von %d", "%d sur %d") \
    X(JUMP, "JUMP", "SPRUNG", "SAUT") X(SECONDS, "%.1f seconds", "%.1f Sekunden", "%.1f secondes") \
    X(GATE, "GATE", "TOR", "PORTE") X(PLUSTIME, "+Time", "+Zeit", "+Temps") \
    X(CLOSE, "CLOSE!", "KNAPP!", "DE JUSTESSE !") X(CRATE, "FREE COFFEE", "GRATISKAFFEE", "CAFÉ GRATUIT") \
    X(GO, "GO!", "LOS!", "PARTEZ !") \
    X(BOOSTING, "BOOST!", "BOOST!", "BOOST !") X(READY, "BOOST READY", "BOOST BEREIT", "BOOST PRÊT") \
    X(ONCOMING, "ONCOMING", "GEGENVERKEHR", "CONTRESENS") \
    X(OF6, "of 6", "von 6", "sur 6") X(GATES, "Gate %d/%d", "Tor %d/%d", "Porte %d/%d") X(CRATES, "Coffee %d/%d", "Kaffee %d/%d", "Cafés %d/%d") \
    X(STARTRACE, "Y: Start race", "Y: Rennen starten", "Y : Lancer la course") \
    X(PAUSE, "PAUSED", "PAUSE", "PAUSE") X(CONTINUE, "Continue", "Weiter", "Continuer") X(TOTITLE, "Title screen", "Zum Titel", "Écran titre") \
    X(WON, "YOU WIN!", "GEWONNEN!", "GAGNÉ !") X(BEATEN, "BEATEN", "GESCHLAGEN", "BATTU") X(TIMEUP, "TIME UP", "ZEIT VORBEI", "TEMPS ÉCOULÉ") \
    X(JOKE0, "Please take a number.", "Bitte eine Nummer ziehen.", "Prenez un ticket.") \
    X(JOKE1, "That needs a form.", "Dafür gibt es ein Formular.", "Il faut un formulaire.") \
    X(JOKE2, "Still beats the meeting.", "Besser als das Meeting.", "Mieux que la réunion.") \
    X(JOKE3, "Parked. Technically.", "Geparkt. Gewissermaßen.", "Garé. En théorie.") \
    X(JOKE4, "Finally, some news.", "Endlich mal was los.", "Enfin du nouveau.") \
    X(JOKE5, "Your insurer sighs.", "Die Versicherung seufzt.", "Votre assureur soupire.") \
    X(JOKE6, "Noted in the minutes.", "Kommt ins Protokoll.", "Noté au procès-verbal.") \
    X(JOKE7, "It was beige anyway.", "War eh nur beige.", "Il était beige, de toute façon.") \
    X(JOKE8, "Lunch break extended.", "Mittagspause verlängert.", "Pause déjeuner prolongée.") \
    X(JOKE9, "Nobody looked up.", "Niemand hat aufgeschaut.", "Personne n'a levé les yeux.") \
    X(WET, "SPLASH", "PLATSCH", "PLOUF") X(WETSUB, "No swimming on weekdays", "Baden werktags verboten", "Baignade interdite en semaine") \
    X(PLANE, "BOARDING FAILED", "BOARDING MISSLUNGEN", "EMBARQUEMENT RATÉ") X(PLANESUB, "Hand luggage only", "Nur Handgepäck erlaubt", "Bagage à main uniquement") \
    X(AREA1, "BEIGE BEACH", "BEIGER STRAND", "PLAGE BEIGE") X(AREA1S, "Sandcastles need a permit", "Sandburgen nur mit Genehmigung", "Châteaux de sable sur autorisation") \
    X(AREA2, "HARBOUR", "HAFEN", "PORT") X(AREA2S, "Main export: paper clips", "Hauptexport: Büroklammern", "Exporte surtout des trombones") \
    X(AREA3, "THE CANAL", "DER KANAL", "LE CANAL") X(AREA3S, "Bridges open when it suits nobody", "Brücken öffnen, wenn es keinem passt", "Les ponts gênent tout le monde") \
    X(AREA4, "CAR PARK", "PARKHAUS", "PARKING") X(AREA4S, "Exit via the roof", "Ausfahrt über das Dach", "Sortie par le toit") \
    X(AREA5, "INDUSTRY", "INDUSTRIEGEBIET", "ZONE INDUSTRIELLE") X(AREA5S, "Home of the grey crayon", "Heimat des grauen Buntstifts", "Berceau du crayon gris") \
    X(AREA6, "FOREST", "WALD", "FORÊT") X(AREA6S, "All 160 trees are numbered", "Alle 160 Bäume sind nummeriert", "Les 160 arbres sont numérotés") \
    X(AREA7, "AIRPORT", "FLUGHAFEN", "AÉROPORT") X(AREA7S, "All flights go to Dullsville", "Alle Flüge gehen nach Dullsville", "Tous les vols vont à Dullsville") \
    X(AREA8, "MOUNT MILD", "MITTELBERG", "MONT MOYEN") X(AREA8S, "The view is adequate", "Die Aussicht ist ausreichend", "La vue est correcte") \
    X(AREA9, "TUNNEL", "TUNNEL", "TUNNEL") X(AREA9S, "Highlight of the city tour", "Höhepunkt der Stadtrundfahrt", "Clou de la visite guidée") \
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
