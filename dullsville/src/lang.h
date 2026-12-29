/* Every text of the game: English (default), German, French. The name of the game and the signs in the city stay.
   L(ID) is the text in the current language; UTF-8, letters must be in tools/make_assets.py. */
#ifndef DD_LANG_H
#define DD_LANG_H
enum { EN, DE, FR, NLANG };
#define TEXTS(X) \
    X(LANGUAGE, "Language: English", "Sprache: Deutsch", "Langue : Français") \
    X(FREE, "Free Ride", "Freie Fahrt", "Balade libre") \
    X(SPRINT, "Sprint", "Sprint", "Sprint") \
    X(HUNT, "Takedown", "Takedown", "Takedown") \
    X(TIME, "Time Trial", "Zeitfahren", "Contre-la-montre") \
    X(HILL, "Hill Climb", "Bergrennen", "Course de côte") X(DRIFT, "Drift", "Drift", "Drift") X(DRAG, "Drag Race", "Drag Race", "Dragster") X(STUNT, "Stunt Race", "Stuntrennen", "Course de cascades") \
    X(H_FREE, "Nothing ever happens here. Go on, then.", "Hier passiert nie etwas. Na dann los.", "Ici, il ne se passe jamais rien.") \
    X(H_SPRINT, "Finish first, gates give time", "Als Erster ins Ziel, Tore geben Zeit", "Finissez premier, portes : +temps") \
    X(H_HUNT, "Ram the rivals into the walls", "Ramme die Rivalen in die Wände", "Poussez vos rivaux dans les murs") \
    X(H_TIME, "Every gate gives time", "Jedes Tor gibt Zeit", "Chaque porte donne du temps") \
    X(H_HILL, "Up, over, and mind the edge", "Hoch, drüber und Vorsicht am Rand", "Montez, descendez, attention au bord") \
    X(H_DRIFT, "Slide for points, gates multiply", "Quer gibt Punkte, Tore vervielfachen", "Glissez : points, portes : multiplicateur") \
    X(H_DRAG, "A: shift, left/right: lane, X: boost", "A: Schalten, links/rechts: Spur, X: Boost", "A : vitesse, gauche/droite : file, X : boost") \
    X(H_STUNT, "Ramps, loops, first place", "Rampen, Loopings, Platz eins", "Tremplins, loopings, première place") \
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
    X(OF6, "of %d", "von %d", "sur %d") X(GATES, "Gate %d/%d", "Tor %d/%d", "Porte %d/%d") X(CRATES, "Coffee %d/%d", "Kaffee %d/%d", "Cafés %d/%d") \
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
    X(WANTED, "PUBLIC ORDER OFFICE", "DAS ORDNUNGSAMT", "BRIGADE DE L'ORDRE") X(MORESTARS, "ANOTHER FORM FILED", "NOCH EIN FORMULAR", "ENCORE UN FORMULAIRE") \
    X(CHARGE0, "Charge: excessive excitement", "Vorwurf: unnötige Aufregung", "Motif : excès d'enthousiasme") \
    X(CHARGE1, "Charge: driving with intent", "Vorwurf: Fahren mit Absicht", "Motif : conduite volontaire") \
    X(CHARGE2, "Charge: waking the mayor", "Vorwurf: Bürgermeister geweckt", "Motif : réveil du maire") \
    X(CHARGE3, "Charge: unlicensed fun", "Vorwurf: Spaß ohne Antrag", "Motif : amusement sans permis") \
    X(CHARGE4, "Charge: noise after 9 am", "Vorwurf: Lärm nach 9 Uhr", "Motif : bruit après 9 h") \
    X(ESCAPED, "CASE CLOSED", "AKTE GESCHLOSSEN", "DOSSIER CLASSÉ") X(ESCAPEDSUB, "It is their lunch break", "Die haben jetzt Mittagspause", "C'est leur pause déjeuner") \
    X(BUSTED, "FINED", "VERWARNT", "VERBALISÉ") X(FINE, "-%d points, payable in triplicate", "-%d Punkte, in dreifacher Ausfertigung", "-%d points, en trois exemplaires") \
    X(PAINTED, "FRESH PAINT", "FRISCH LACKIERT", "PEINTURE FRAÎCHE") X(PAINTEDSUB, "Boost filled, dignity sold separately", "Boost voll, Würde kostet extra", "Boost rempli, dignité en option") \
    X(PAINTEDHOT, "Legally a completely different car", "Rechtlich ein ganz anderes Auto", "Légalement, une tout autre voiture") \
    X(WORKSHOP, "WORKSHOP", "WERKSTATT", "ATELIER") X(PAINT, "Paint", "Lack", "Peinture") X(STRIPE, "Stripes", "Streifen", "Bandes") X(DONE, "A: Done", "A: Fertig", "A : Terminé") \
    X(P0, "Copper", "Kupfer", "Cuivre") X(P1, "Beige", "Beige", "Beige") X(P2, "Bold Beige", "Mutiges Beige", "Beige audacieux") X(P3, "Red Tape", "Amtsrot", "Rouge administratif") \
    X(P4, "Blue Monday", "Montagsblau", "Bleu lundi") X(P5, "Office Plant", "Büropflanze", "Plante verte") X(P6, "Sticky Note", "Haftnotiz", "Pense-bête") \
    X(P7, "Aubergine", "Aubergine", "Aubergine") X(P8, "Printer Paper", "Druckerpapier", "Papier blanc") X(P9, "Black Coffee", "Schwarzer Kaffee", "Café noir") \
    X(S0, "None", "Keine", "Aucune") X(S1, "White", "Weiß", "Blanches") X(S2, "Black", "Schwarz", "Noires") X(S3, "Red", "Rot", "Rouges") X(S4, "Teal", "Türkis", "Turquoise") \
    X(PED0, "Don't worry, you will be reincarnated.", "Keine Sorge, du wirst wiedergeboren.", "Pas de panique, tu seras réincarné.") \
    X(PED1, "Next life: pigeon.", "Nächstes Leben: Taube.", "Prochaine vie : pigeon.") \
    X(PED2, "Please take a cloud.", "Bitte eine Wolke ziehen.", "Prenez un nuage.") \
    X(PED3, "Reincarnation office: 9 to 12.", "Wiedergeburtsamt: 9 bis 12 Uhr.", "Bureau de réincarnation : 9 h à 12 h.") \
    X(PED4, "Back by Monday.", "Montag wieder da.", "De retour lundi.") \
    X(PEDSUB, "Two stars, effective immediately", "Zwei Sterne, sofort vollstreckbar", "Deux étoiles, effet immédiat") \
    X(GRANNY, "GRANNY AIRLINES", "OMA AIRLINES", "MAMIE AIRLINES") X(GRANNYSUB, "Departure without delay", "Abflug ohne Verspätung", "Départ sans retard") \
    X(TOASTY, "TOASTY!", "TOASTY!", "TOASTY!") \
    X(INTRO, "Intro", "Vorspann", "Intro") X(SKIP, "Start: Skip", "Start: Überspringen", "Start : Passer") \
    X(IN0, "Nine to five. Day 4,015.", "Neun bis fünf. Tag 4.015.", "De neuf à cinq. Jour 4 015.") \
    X(IN1, "Still nine to five.", "Immer noch neun bis fünf.", "Toujours de neuf à cinq.") \
    X(IN2, "That is quite enough.", "Jetzt reicht es.", "Ça suffit.") \
    X(IN3, "His colleagues noticed on Thursday.", "Den Kollegen fiel es am Donnerstag auf.", "Ses collègues l'ont remarqué jeudi.") \
    X(IN4, "Please enjoy the music.", "Bitte genießen Sie die Musik.", "Veuillez apprécier la musique.") \
    X(IN5, "His car. Technically.", "Sein Auto. Gewissermaßen.", "Sa voiture. En théorie.") \
    X(IN6, "The board's cars. That was his bonus.", "Die Autos vom Vorstand. Das war sein Bonus.", "Les voitures de la direction. Sa prime.") \
    X(IN7, "Which one is not yours?", "Welches gehört dir nicht?", "Laquelle n'est pas à vous ?") \
    X(IN8, "Borrowed. Indefinitely.", "Geliehen. Auf unbestimmte Zeit.", "Empruntée. Pour toujours.") \
    X(BORROW, "A: Borrow", "A: Ausleihen", "A : Emprunter") \
    X(MAIL, "NEW MESSAGE (412)", "NEUE NACHRICHT (412)", "NOUVEAU MESSAGE (412)") X(MAILSUB, "Meeting about the meetings", "Meeting über die Meetings", "Réunion sur les réunions") \
    X(AUTODJ, "AUTO DJ", "AUTO-DJ", "DJ AUTO") X(RADIOOFF, "RADIO OFF", "RADIO AUS", "RADIO ÉTEINTE") \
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
    X(CIRCUIT, "Circuit", "Rundkurs", "Circuit") X(RACEMAP, "Race Map", "Rennkarte", "Carte des courses") X(MULTI, "Multiplayer", "Mehrspieler", "Multijoueur") \
    X(FOLLOW, "Follow the arrow", "Folge dem Pfeil", "Suivez la flèche") X(OPENMAP, "Y: Race map", "Y: Rennkarte", "Y : Carte") \
    X(MAPKEYS, "A: Start   Y: Drive there   X: Trouble   B: Back", "A: Start   Y: Hinfahren   X: Ärger   B: Zurück", "A : Jouer   Y : Y aller   X : Pagaille   B : Retour") \
    X(W1, "VISITORS", "BESUCH VON OBEN", "DES VISITEURS") X(W2, "THE CANAL NEWT", "DER KANALMOLCH", "LE TRITON DU CANAL") X(W3, "THE OFFICE SLOTH", "DAS BÜROFAULTIER", "LE PARESSEUX DE BUREAU") X(W4, "ZOMBIE OUTBREAK", "ZOMBIE-PANDEMIE", "PANDÉMIE DE ZOMBIES") \
    X(WHOW1, "They take people. Cut the beam!", "Sie nehmen Leute mit. Durch den Strahl!", "Ils enlèvent les gens. Coupez le rayon !") X(WHOW2, "Ram its toes at full speed", "Ramme seine Zehen mit Vollgas", "Foncez dans ses orteils") \
    X(WHOW3, "Dodge the filing cabinets", "Weiche den Aktenschränken aus", "Évitez les armoires") X(WHOW4, "Run them over. No stars today.", "Umfahren! Heute ohne Sterne.", "Renversez-les. Sans étoiles aujourd'hui.") \
    X(WWON1, "THEY LEFT A BAD REVIEW", "SCHLECHT BEWERTET, ABGEREIST", "PARTIS, MAUVAISE NOTE") X(WWON2, "BACK TO THE CANAL", "ZURÜCK IN DEN KANAL", "RETOUR AU CANAL") X(WWON3, "IT FELL ASLEEP", "ES IST EINGESCHLAFEN", "IL S'EST ENDORMI") X(WWON4, "EVERYBODY BACK TO WORK", "ALLE ZURÜCK ZUR ARBEIT", "TOUS AU TRAVAIL") \
    X(WPOINTS, "+3000", "+3000", "+3000") X(WOVER, "THAT WAS ODD", "DAS WAR SELTSAM", "C'ÉTAIT BIZARRE") \
    X(WLOST1, "%d people on holiday in space", "%d Leute im Urlaub im All", "%d personnes en vacances dans l'espace") X(WLOST2, "%d sore toes. It went for lunch.", "%d wunde Zehen. Es ist in der Pause.", "%d orteils meurtris. Il déjeune.") \
    X(WLOST3, "%d cabinets dodged. Its shift is over.", "%d Schränke verfehlt. Es hat Feierabend.", "%d armoires évitées. Fin de service.") X(WLOST4, "%d cured. The rest called in sick.", "%d geheilt. Der Rest ist krankgemeldet.", "%d guéris. Les autres sont en congé.") \
    X(WTAKEN, "ABDUCTED", "ENTFÜHRT", "ENLEVÉ") X(WTAKENSUB, "Finally out of the office", "Endlich raus aus dem Büro", "Enfin sorti du bureau") X(WDOWN, "BEAM CUT!", "STRAHL GEKAPPT!", "RAYON COUPÉ !") X(WDOWNSUB, "No parking permit", "Kein Parkausweis", "Pas de permis de stationner") \
    X(WTOE, "OUCH!", "AUA!", "AÏE !") X(WTOESUB, "Right on the toe", "Genau auf den Zeh", "En plein sur l'orteil") X(WSTEP, "FLATTENED", "PLATT", "APLATI") X(WSTEPSUB, "It did not even notice", "Es hat nichts gemerkt", "Il n'a rien remarqué") X(WWET, "CAR WASH!", "WAGENWÄSCHE!", "LAVAGE !") \
    X(WFILED, "FILED UNDER W", "ABGELEGT UNTER W", "CLASSÉ SOUS A") X(WFILEDSUB, "W for wreck", "W wie Wrack", "A comme accident") X(WEATEN, "THEY ATE THE BUMPER", "STOSSSTANGE GEFRESSEN", "PARE-CHOCS DÉVORÉ") X(WEATENSUB, "Keep moving", "Immer in Bewegung bleiben", "Ne vous arrêtez pas") \
    X(WZ0, "Meeting adjourned", "Sitzung vertagt", "Réunion ajournée") X(WZ1, "Early retirement", "Vorruhestand", "Retraite anticipée") X(WZ2, "Get well soon", "Gute Besserung", "Bon rétablissement") X(MAPKEYS2, "A: Start   B: Back", "A: Start   B: Zurück", "A : Jouer   B : Retour") \
    X(BEST, "Best: %s", "Rekord: %s", "Record : %s") X(NEVER, "Not driven yet", "Noch nie gefahren", "Jamais courue") X(LEVEL, "Rivals", "Gegner", "Rivaux") X(LAPS, "%d laps", "%d Runden", "%d tours") \
    X(MEDALS, "Medals %d/%d", "Medaillen %d/%d", "Médailles %d/%d") X(NEON, "Neon", "Neon", "Néon") \
    X(N0, "None", "Keins", "Aucun") X(N1, "Cyan", "Cyan", "Cyan") X(N2, "Pink", "Pink", "Rose") X(N3, "Green", "Grün", "Vert") X(N4, "Violet", "Violett", "Violet") X(N5, "Orange", "Orange", "Orange") X(N6, "Red", "Rot", "Rouge") X(N7, "Blue", "Blau", "Bleu") \
    X(JOIN, "A: Join", "A: Mitmachen", "A : Rejoindre") X(PLAYER, "Player %d", "Spieler %d", "Joueur %d") X(NEEDTWO, "One more controller, please", "Noch ein Controller, bitte", "Encore une manette, svp") \
    X(KEYS, "Controls", "Steuerung", "Commandes") X(H_DRAG2, "R: shift, left/right: lane, L: boost", "R: Schalten, links/rechts: Spur, L: Boost", "R : vitesse, gauche/droite : file, L : boost") \
    X(PEDALS, "Accelerate, brake", "Gas, Bremse", "Accélérer, freiner") X(SENS, "Steering", "Lenkung", "Direction") X(BACK, "Back", "Zurück", "Retour") \
    X(PDL0, "R and L", "R und L", "R et L") X(PDL1, "A and X", "A und X", "A et X") X(SENS0, "Normal", "Normal", "Normale") X(SENS1, "Gentle", "Sanft", "Douce") X(SENS2, "Quick", "Flott", "Vive") \
    X(KSTEER, "Steer", "Lenken", "Diriger") X(KPAD, "Stick, D-pad left/right", "Stick, Kreuz links/rechts", "Stick, croix gauche/droite") X(KGAS, "Accelerate", "Gas geben", "Accélérer") X(KBRAKE, "Brake, reverse", "Bremsen, rückwärts", "Freiner, reculer") \
    X(KBOOST, "Boost", "Boost", "Boost") X(KHAND, "Handbrake: drift", "Handbremse: driften", "Frein à main : drift") X(KLOOK, "Look back", "Blick zurück", "Regarder derrière") X(KMAP, "Race map, start race", "Rennkarte, Rennen starten", "Carte, lancer la course") \
    X(KRADIO, "Radio", "Radio", "Radio") X(KUPDOWN, "D-pad up/down", "Kreuz hoch/runter", "Croix haut/bas") X(KDRAG, "Drag race: shift, boost", "Drag Race: Schalten, Boost", "Drag : vitesse, boost") X(KEYSKEYS, "Left/right: Change   B: Back", "Links/rechts: Ändern   B: Zurück", "Gauche/droite : Changer   B : Retour") \
    X(LOBBYKEYS, "Left/right: Car   Up/down: Paint   Start: Map", "Links/rechts: Wagen   Hoch/runter: Lack   Start: Karte", "Gauche/droite : Voiture   Haut/bas : Peinture   Start : Carte") \
    X(PERFECT, "PERFECT SHIFT", "PERFEKT GESCHALTET", "PASSAGE PARFAIT") X(GOODSHIFT, "GOOD SHIFT", "GUT GESCHALTET", "BON PASSAGE") X(EARLY, "TOO EARLY", "ZU FRÜH", "AVANT L'HEURE") X(LATE, "TOO LATE", "ZU SPÄT", "TROP TARD") \
    X(LAUNCH, "PERFECT LAUNCH", "PERFEKTER START", "DÉPART PARFAIT") X(BLOWN, "ENGINE RESIGNED", "MOTOR HAT GEKÜNDIGT", "MOTEUR DÉMISSIONNÉ") X(BLOWNSUB, "Effective immediately", "Fristlos", "Effet immédiat") X(SHIFT, "SHIFT!", "SCHALTEN!", "PASSEZ !") \
    X(LOOPING, "LOOPHOLE!", "LOOPING!", "LOOPING !") X(TOOSLOW, "GRAVITY WINS", "SCHWERKRAFT SIEGT", "LA GRAVITÉ GAGNE") X(TOOSLOWSUB, "Loops need speed", "Loopings brauchen Tempo", "Un looping demande de la vitesse") \
    X(FINISHED, "FINISHED", "IM ZIEL", "ARRIVÉE") X(GOLD, "GOLD", "GOLD", "OR") X(SILVER, "SILVER", "SILBER", "ARGENT") X(BRONZE, "BRONZE", "BRONZE", "BRONZE") X(POINTS, "%d points", "%d Punkte", "%d points") X(NOTDONE, "not finished", "nicht im Ziel", "abandon") \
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
