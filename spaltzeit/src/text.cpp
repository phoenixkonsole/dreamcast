// Englische Fassung: links der Text aus dem Quelltext, rechts die Übersetzung.
// tests/texts.py prüft, dass keiner fehlt und jede Zeile auf den Bildschirm passt.
#include "text.h"
#include <cstdint>
#include <cstring>

namespace text {
bool english = false;

namespace {
struct Pair { const char *de, *en; };
constexpr Pair TABLE[] = {
    // Titelbild, Anzeige
    {"Kapitel 1: Der Spalt", "Chapter 1: The Rift"},
    {"Kapitel 2: Die Pyramide", "Chapter 2: The Pyramid"},
    {"Kapitel 3: Das Eis", "Chapter 3: The Ice"},
    {"Kapitel 4: Camelot", "Chapter 4: Camelot"},
    {"Weiterspielen", "Continue"},
    {"Sprache: Deutsch", "Language: English"},
    {"START drücken", "Press START"},
    {"ENTER drücken", "Press ENTER"},
    {"Keine Memory Card: Der Spielstand wird nicht gesichert", "No memory card: progress will not be saved"},
    {"Speichert …", "Saving …"},
    {"Gesichert", "Saved"},
    {"Memory Card voll: 2 Blöcke nötig", "Memory card full: 2 blocks needed"},
    {"Speichern misslungen", "Could not save"},
    {"Du bist gefallen", "You have fallen"},
    {"START: noch einmal versuchen", "START: try again"},
    {"ENTER: noch einmal versuchen", "ENTER: try again"},
    {"Pause", "Paused"},
    {"Weiter", "Resume"},
    {"Zum Titelbild", "Back to title"},
    {"Der letzte Abschnitt beginnt dann von vorn", "The current section will start over"},
    {"Rumpf", "Hull"},
    {"Rohr", "Barrel"},
    {"Rohr zu heiß!", "Barrel too hot!"},
    {"Versteckt", "Hidden"},
    {"%d Pfeil", "%d arrow"},
    {"%d Pfeile", "%d arrows"},
    {"Hohepriester", "High Priest"},
    {"König Morcant", "King Morcant"},
    {"R: zuschlagen, halten für den Hieb von oben\nL: Schild      Steuerkreuz rechts: Schildstoß", "R: strike, hold for an overhead blow\nL: shield      D-pad right: shield bash"},
    {"Maus links: zuschlagen, halten für den Hieb von oben\nMaus rechts: Schild      R: Schildstoß", "Left mouse: strike, hold for an overhead blow\nRight mouse: shield      R: shield bash"},
    {"Die Disc lässt sich nicht lesen.\nBitte neu starten.", "The disc cannot be read.\nPlease restart."},

    // Vorspiel
    {"Verteidige das Dorf", "Defend the village"},
    {"In Deckung!", "Take cover!"},
    {"Lauf! Durch den Dschungel zum Hubschrauber", "Run! Through the jungle to the helicopter"},
    {"Rein in den Hubschrauber", "Get in the helicopter"},
    {"Halte den Boden frei", "Keep the ground clear"},
    {"Zentrales Hochland, Vietnam\nNovember 1968", "Central Highlands, Vietnam\nNovember 1968"},
    {"Ein Dorf, das auf keiner Karte steht.\n02:40 Uhr. Sechs Mann.\nSeit einer Stunde kein Funk.", "A village that is on no map.\n0240 hours. Six men.\nNo radio for an hour."},
    {"Brandt, auf die Beine! Sie kommen über die Reisfelder!", "Brandt, on your feet! They're coming across the paddies!"},
    {"Ich habe Luftunterstützung! Zwei Phantoms … die sind viel zu nah!", "I've got air support! Two Phantoms … they're way too close!"},
    {"Napalm! Raus hier! Alle zum Hubschrauber, lauft!", "Napalm! Get out! Everybody to the chopper, run!"},
    {"Ich gehe vor. Bleibt auf dem Pfad!", "I'll take point. Stay on the trail!"},
    {"Kowalski! … Bambusfalle. Er ist tot. Augen auf den Boden!", "Kowalski! … Bamboo trap. He's dead. Eyes on the ground!"},
    {"Drähte! Nicht drauftreten, springt drüber!", "Tripwires! Don't step on them, jump over!"},
    {"Mein Bein! Wo ist mein Bein?! Mama!", "My leg! Where's my leg?! Mama!"},
    {"Dem hilft keiner mehr. Weiter, Brandt, weiter!", "Nobody can help him now. Move, Brandt, move!"},
    {"Kontakt! Vor uns, zwischen den Bäumen!", "Contact! Up ahead, between the trees!"},
    {"Ich seh nichts mehr! Mein Gesicht! Helft mir!", "I can't see! My face! Help me!"},
    {"Ich höre den Rotor! Noch hundert Meter!", "I hear the rotor! Another hundred meters!"},
    {"Rein, rein, rein! Ich warte nicht!", "Get in, get in, get in! I'm not waiting!"},
    {"Brandt, ans MG! Links unten, die ganze Baumlinie!", "Brandt, on the gun! Down left, the whole tree line!"},
    {"Rakete! Festhalten!", "Rocket! Hang on!"},
    {"Noch ein Trupp, halb links! Gib ihnen Zunder!", "Another squad, ten o'clock! Let them have it!"},
    {"Noch eine Runde, dann drehen wir ab nach Hause.", "One more pass, then we turn for home."},
    {"Treffer! Heckrotor weg! Wir drehen uns!", "We're hit! Tail rotor's gone! We're spinning!"},
    {"Was ist das da vorn? Der Himmel … der reißt auf!", "What's that up ahead? The sky … it's tearing open!"},

    // Kapitel 1
    {"Hinter dem Spalt ist kein Lärm,\nkein Funkverkehr, kein Krieg.", "Beyond the rift there is no noise,\nno radio chatter, no war."},
    {"Nur wieder heißer, nasser Wald.\nUnd Trommeln.", "Only hot, wet forest again.\nAnd drums."},
    {"Über den Bäumen steht eine Pyramide.\nAuf ihrer Spitze flackert ein Spalt.", "A pyramid rises above the trees.\nA rift flickers at its peak."},
    {"SPALTZEIT\nEnde von Kapitel 1", "SPALTZEIT\nEnd of Chapter 1"},
    {"Vorlagen, verändert, CC BY 4.0\nTomas Ibar, Arion Digital, gutaro\nTactical_Beard, A Rem, evolveduk\nadam127, alint, The_Structure_World", "Source models, modified, CC BY 4.0\nTomas Ibar, Arion Digital, gutaro\nTactical_Beard, A Rem, evolveduk\nadam127, alint, The_Structure_World"},
    {"Vorlagen, verändert, CC BY 4.0\nDJMaesen, jesamabin, skartemka\nDuane's Mind, 1catalogue, Dwi Widodo\nKevin S. Tran, Berk Gedik, Kigha", "Source models, modified, CC BY 4.0\nDJMaesen, jesamabin, skartemka\nDuane's Mind, 1catalogue, Dwi Widodo\nKevin S. Tran, Berk Gedik, Kigha"},
    {"Gemeinfrei: Fotos von Poly Haven,\nKöpfe von MakeHuman,\nTöne von OpenGameArt\nLinks und Lizenzen: CREDITS.md", "Public domain: photos by Poly Haven,\nheads by MakeHuman,\nsounds from OpenGameArt\nLinks and licenses: CREDITS.md"},
    {"Hol das Gewehr am Wrack", "Get the rifle at the wreck"},
    {"Folge dem Pfad zum roten Rauch", "Follow the trail to the red smoke"},
    {"Verteidige Ruiz", "Defend Ruiz"},
    {"Bring das Funkgerät auf die Anhöhe", "Take the radio up the hill"},
    {"Halte die Stellung, bis der Funk steht", "Hold your position until the radio works"},
    {"Erreiche den Spalt in der Schlucht", "Reach the rift in the gorge"},
    {"Funkgerät", "Radio"},
    {"Brandt! Du lebst. Hol dein Gewehr, es liegt am Wrack.", "Brandt! You're alive. Get your rifle, it's by the wreck."},
    {"Roter Rauch im Norden, das ist Ruiz. Geh vor, ich gebe dir Deckung.", "Red smoke to the north, that's Ruiz. Take the lead, I'll cover you."},
    {"Das sind keine Elefanten. Das ist … unmöglich.", "Those aren't elephants. That's … impossible."},
    {"Runter! Sie kommen aus den Farnen!", "Get down! They're coming out of the ferns!"},
    {"Mein Bein ist hin. Nimm das Funkgerät, rauf auf die Anhöhe.", "My leg's done for. Take the radio, get up that hill."},
    {"… hier Falke Zwei … Datum prüfen … wir sehen zwei Monde …", "… this is Falcon Two … check the date … we see two moons …"},
    {"Der Spalt! Er steht noch offen, in der Schlucht im Osten. Los!", "The rift! It's still open, in the gorge to the east. Go!"},
    {"Links von dir, im Gebüsch!", "On your left, in the bushes!"},
    {"Rechts, da bewegt sich was!", "On the right, something's moving!"},
    {"Hinter dir, Brandt!", "Behind you, Brandt!"},
    {"Mich hat's erwischt! Halt sie mir vom Leib!", "I'm hit! Keep them off me!"},
    {"Geht schon wieder. Weiter.", "I'm all right. Let's move."},
    {"Etwas Großes. Ducken, in die Farne, leise bleiben.", "Something big. Get low, into the ferns, stay quiet."},

    // Kapitel 2
    {"Folge dem Pfad, den Trommeln nach", "Follow the trail towards the drums"},
    {"Wehr die Jäger ab", "Fight off the hunters"},
    {"Nimm den Bogen am Feuer", "Take the bow by the fire"},
    {"Durch das Dorf zur Pyramide", "Through the village to the pyramid"},
    {"Steig die Treppe hinauf", "Climb the stairs"},
    {"Besiege den Hohepriester", "Defeat the High Priest"},
    {"Geh durch den Spalt", "Go through the rift"},
    {"Kapitel 2\nDie Pyramide", "Chapter 2\nThe Pyramid"},
    {"Ruiz ist zurückgeblieben.\nBrandt und Whitlock gehen weiter.\nEin Magazin, dann ist Schluss.", "Ruiz stayed behind.\nBrandt and Whitlock press on.\nOne magazine, and that's it."},
    {"Ein Sturz durch weißes Licht.\nDann Schnee im Gesicht.", "A fall through white light.\nThen snow in your face."},
    {"Hörner. Stahl.\nZwei Heere auf dem Eis,\nund wir genau dazwischen.", "Horns. Steel.\nTwo armies on the ice,\nand us right in between."},
    {"Vorlagen in Kapitel 2 (CC BY 4.0, verändert):\nGeorgia.Perry, jesusmolina, naomimoore, flioink,\nrankinstudio, scrampunk, Amarveer, koss2712,\nTactical_Beard, den4ik4irik, Abimael Gonzalez", "Models in Chapter 2 (CC BY 4.0, modified):\nGeorgia.Perry, jesusmolina, naomimoore, flioink,\nrankinstudio, scrampunk, Amarveer, koss2712,\nTactical_Beard, den4ik4irik, Abimael Gonzalez"},
    {"SPALTZEIT\nEnde von Kapitel 2", "SPALTZEIT\nEnd of Chapter 2"},
    {"Trommeln. Hier leben Menschen. Halt den Kopf unten, Brandt.", "Drums. There are people here. Keep your head down, Brandt."},
    {"Zwanzig Schuss. Danach werfe ich mit Steinen.", "Twenty rounds. After that I'm throwing rocks."},
    {"Pfeile! Zwischen den Bäumen, in Deckung!", "Arrows! Between the trees, take cover!"},
    {"Ich bin auch leer. Da am Feuer liegen ihre Bögen. Nimm einen!", "I'm out too. Their bows are by the fire. Take one!"},
    {"Als Junge habe ich damit Hasen gejagt. Lange her.", "I hunted rabbits with one of these as a boy. Long time ago."},
    {"Das Dorf. Ein Bogen macht keinen Lärm. Geduckt durchs Gras, dann merken sie nichts.", "The village. A bow makes no noise. Stay low in the grass and they won't notice."},
    {"Sie halten sich Raptoren. Wie Hunde.", "They keep raptors. Like dogs."},
    {"Sie haben uns gesehen!", "They've seen us!"},
    {"Da oben, der Spalt! Die Treppe ist der einzige Weg.", "Up there, the rift! The stairs are the only way."},
    {"Schützen auf den Absätzen! Nicht stehen bleiben!", "Archers on the ledges! Keep moving!"},
    {"Kein Wort verstanden. Freundlich war es nicht.", "Didn't understand a word. It wasn't friendly."},
    {"Der Spalt schützt ihn! Erst seine Krieger!", "The rift is shielding him! His warriors first!"},
    {"Spürst du das? Kälte. Da drüben schneit es.", "Feel that? Cold. It's snowing over there."},
    {"Zieh die Pfeile wieder raus, wir brauchen jeden.", "Pull the arrows back out, we need every one."},

    // Kapitel 3
    {"Entscheide dich: Nimm das Schwert von Artus", "Make your choice: take Arthur's sword"},
    {"Halte die Linie", "Hold the line"},
    {"Zurück ans Ufer, runter vom Eis!", "Back to the shore, get off the ice!"},
    {"Besiege König Morcant", "Defeat King Morcant"},
    {"Folge Artus nach Camelot", "Follow Arthur to Camelot"},
    {"Kapitel 3\nDas Eis", "Chapter 3\nThe Ice"},
    {"Der Winter eines Jahres,\ndas niemand aufgeschrieben hat.", "The winter of a year\nthat no one wrote down."},
    {"Camelot.\nEin Dach, ein Feuer, heißer Wein.\nZum ersten Mal schläft Whitlock durch.", "Camelot.\nA roof, a fire, hot wine.\nWhitlock sleeps through for once."},
    {"Über dem Nordturm steht\nin dieser Nacht ein violettes Licht.\nDer Hofzauberer fehlt beim Mahl.", "That night a violet light\nstands above the north tower.\nThe court wizard misses supper."},
    {"Vorlagen in Kapitel 3 (CC BY 4.0, verändert):\nWolf3D, mykola, SomeDude, JakeHoughton,\nnaminoff, m4rcu5j4ck50n, soidev, Raymond,\nLady Lion Studios, LucasPresoto, ArchViz,\nPeter Nox, IZ, iedalton, crowinhand,\nClintonAbbott.Art\nWiehern: Peet J van Eeden (CC BY 3.0)", "Models in Chapter 3 (CC BY 4.0, modified):\nWolf3D, mykola, SomeDude, JakeHoughton,\nnaminoff, m4rcu5j4ck50n, soidev, Raymond,\nLady Lion Studios, LucasPresoto, ArchViz,\nPeter Nox, IZ, iedalton, crowinhand,\nClintonAbbott.Art\nNeighing: Peet J van Eeden (CC BY 3.0)"},
    {"SPALTZEIT\nEnde von Kapitel 3", "SPALTZEIT\nEnd of Chapter 3"},
    {"Artus", "Arthur"},
    {"Herold", "Herald"},
    {"Brandt? Steh auf. Das ist Eis. Und das da sind … Ritter.", "Brandt? Get up. This is ice. And those are … knights."},
    {"Keine Patrone, kein Pfeil. Und wir stehen genau in der Mitte.", "No rounds, no arrows. And we're standing right in the middle."},
    {"Sie kommen. Von beiden Seiten!", "Here they come. From both sides!"},
    {"Fremde ohne Farben! Heute gibt es hier nur zwei Seiten. Mein Schwert liegt vor dir.", "Strangers without colors! Today there are only two sides here. My sword lies before you."},
    {"Kniet vor König Morcant, und ihr dürft leben!", "Kneel before King Morcant and you may live!"},
    {"Die da drüben erschlagen Verwundete. Nicht mit uns.", "Those men over there are killing the wounded. Not with us."},
    {"Der mit der Krone hat dir gerade das Leben gerettet. Mir reicht das.", "The one with the crown just saved your life. Good enough for me."},
    {"Dann steh neben mir! Schild hoch, und schlag zu, wenn sie sich öffnen!", "Then stand beside me! Shield up, and strike when they leave an opening!"},
    {"Eine Axt. Mein Alter war Holzfäller. Damit kann ich arbeiten.", "An axe. My old man was a lumberjack. I can work with this."},
    {"Gut gehalten! Sie weichen!", "Well held! They're falling back!"},
    {"Morcants Reiter! Zurück ans Ufer, dort trägt das Eis kein Pferd!", "Morcant's riders! Back to the shore, the ice won't carry a horse there!"},
    {"Nicht umdrehen, Brandt! Lauf!", "Don't look back, Brandt! Run!"},
    {"Das Eis! Es bricht!", "The ice! It's breaking!"},
    {"Da kommt einer wieder raus. In voller Rüstung!", "One of them is climbing back out. In full armor!"},
    {"Dein König kniet im Schnee. Wer bist du, dass du noch stehst?", "Your king kneels in the snow. Who are you to still be standing?"},
    {"Er ist gepanzert! Wehr den Hieb im letzten Moment ab, dann ist er offen!", "He's armored! Block the blow at the last moment, then he's open!"},
    {"Zu mir! Bringt mir seinen Kopf!", "To me! Bring me his head!"},
    {"Du hast gestanden, wo ich lag. Das vergesse ich nicht. Kommt mit mir.", "You stood where I had fallen. I will not forget that. Come with me."},
    {"Ein warmes Bett, Brandt. Mehr will ich vom Mittelalter nicht.", "A warm bed, Brandt. That's all I want from the Middle Ages."},
    {"Dort. Camelot.", "There. Camelot."},
    {"Dieses Licht über dem Turm … das war gestern nicht da.", "That light above the tower … it wasn't there yesterday."},

    // Kapitel 4
    {"Folge Artus durch die Stadt zur Halle", "Follow Arthur through the city to the hall"},
    {"Lauf zurück zur Südmauer!", "Run back to the south wall!"},
    {"Halte die Mauer", "Hold the wall"},
    {"Zurück zum Markt, haltet sie auf!", "Back to the market, stop them!"},
    {"Hinauf zur Burg!", "Up to the castle!"},
    {"Besiege Mabon", "Defeat Mabon"},
    {"Kapitel 4\nCamelot", "Chapter 4\nCamelot"},
    {"Eine Stunde Fußmarsch durch den Schnee.\nDann Mauern, höher als jeder Baum.", "An hour's march through the snow.\nThen walls, taller than any tree."},
    {"Merlin sagt, der Spalt suche sich\nseine Zeiten selbst.\nEr halte ihn nur offen.", "Merlin says the rift chooses\nits own times.\nHe only holds it open."},
    {"Kein Schnee mehr. Nasses Gras,\nMorgennebel, der Geruch von Pulver.\nIrgendwo schlägt eine Trommel.", "No more snow. Wet grass,\nmorning fog, the smell of powder.\nSomewhere a drum is beating."},
    {"„Rotröcke“, sagt Whitlock.\n„Brandt … das da drüben sind Rotröcke.“", "“Redcoats,” says Whitlock.\n“Brandt … those are redcoats over there.”"},
    {"Vorlagen in Kapitel 4 (CC BY 4.0, verändert):\nDJMaesen, carmenpaloma, jubabuba2512,\niedalton, Cyril43, 3D_Kod, m4rcu5j4ck50n,\npersnetto, Matt LeMoine, matthew.baldini\nMauern und Pflaster: Poly Haven (CC0)", "Models in Chapter 4 (CC BY 4.0, modified):\nDJMaesen, carmenpaloma, jubabuba2512,\niedalton, Cyril43, 3D_Kod, m4rcu5j4ck50n,\npersnetto, Matt LeMoine, matthew.baldini\nWalls and paving: Poly Haven (CC0)"},
    {"SPALTZEIT\nEnde von Kapitel 4", "SPALTZEIT\nEnd of Chapter 4"},
    {"Torwache", "Gate guard"},
    {"Schmied", "Blacksmith"},
    {"Marktfrau", "Market woman"},
    {"Küster", "Sexton"},
    {"Fuhrmann", "Carter"},
    {"Alte Frau", "Old woman"},
    {"Bettler", "Beggar"},
    {"Burgwache", "Castle guard"},
    {"Wache", "Guard"},
    {"Öffnet das Tor! Diese beiden standen auf dem Eis neben mir.", "Open the gate! These two stood beside me on the ice."},
    {"Heiliger … Brandt, das ist eine ganze Stadt.", "Holy … Brandt, that's an entire city."},
    {"Seht euch um, wenn ihr wollt. Ich warte. In der Halle brennt ein Feuer für euch.", "Look around if you like. I can wait. There is a fire burning for you in the hall."},
    {"Fremde in grünem Tuch? Wenn der König sagt, sie sind Freunde, dann sind sie es.", "Strangers in green cloth? If the king says they are friends, then friends they are."},
    {"Drei Nächte hämmern wir jetzt. Der König rüstet, und keiner sagt, gegen wen.", "Three nights we've been hammering. The king is arming, and no one says against whom."},
    {"Kauft Brot, solange es welches gibt! Im Nordturm brennt wieder das violette Licht.", "Buy bread while there is some! The violet light is burning in the north tower again."},
    {"Gestern waren sechs Gräber offen. Von innen.", "Six graves were open yesterday. From the inside."},
    {"Aus dem Süden kommt kein Wagen mehr. Kein einziger.", "No more carts from the south. Not a single one."},
    {"Mabon hat früher Kinder geheilt. Jetzt grüßt er nicht einmal mehr die Lebenden.", "Mabon used to heal children. Now he no longer even greets the living."},
    {"Der alte Merlin ist fort. Seitdem friert es, Herr. Seitdem friert es.", "Old Merlin is gone. It's been freezing ever since, sir. Ever since."},
    {"Die Halle ist links. Der Turm rechts ist verboten. Befehl des Hofzauberers.", "The hall is on the left. The tower on the right is forbidden. Court wizard's orders."},
    {"Setzt euch. An diesem Tisch gibt es kein oben und kein unten.", "Sit down. At this table there is no head and no foot."},
    {"Ein Stuhl ist leer.", "One chair is empty."},
    {"Mabons Stuhl. Mein Hofzauberer. Er war seit der Schlacht nicht mehr hier.", "Mabon's chair. My court wizard. He has not been here since the battle."},
    {"Morcants Männer liegen unter dem Eis. Wer sollte uns heute noch …", "Morcant's men lie beneath the ice. Who would still dare to …"},
    {"Feuer auf der Südmauer! Sie kommen über das Feld! Herr … es sind die Ertrunkenen!", "Fire on the south wall! They're coming across the field! Sire … it's the drowned!"},
    {"Auf die Mauer! Alle auf die Mauer!", "To the wall! Everyone to the wall!"},
    {"Die werfen mit Feuer! Kopf runter und weiter!", "They're throwing fire! Heads down and keep going!"},
    {"Das sind Hunderte. Und keiner von denen atmet.", "There are hundreds of them. And not one is breathing."},
    {"Leitern! Lasst keinen herüber!", "Ladders! Let no one across!"},
    {"Links von dir, Brandt! Da kommt der Nächste hoch!", "On your left, Brandt! Another one's coming up!"},
    {"Camelot. Ich habe eure Toten geweckt. Jetzt hole ich euch dazu.", "Camelot. I have woken your dead. Now you shall join them."},
    {"Das Tor! Zurück zum Markt! Lasst die Mauer!", "The gate! Back to the market! Leave the wall!"},
    {"Hier! Zwischen den Ständen! Hier halten wir sie!", "Here! Between the stalls! We hold them here!"},
    {"Die ganze verdammte Straße brennt!", "The whole damn street is on fire!"},
    {"Es sind zu viele. Hinauf zur Burg! Ich schließe hinter euch!", "There are too many. Up to the castle! I'll close it behind you!"},
    {"Der Junge aus der falschen Zeit. Du riechst nach dem Spalt.", "The boy from the wrong time. You reek of the rift."},
    {"Sein Feuer prallt ab! Heb den Schild im letzten Moment und wirf es zurück!", "His fire bounces off! Raise your shield at the last moment and throw it back!"},
    {"Steht auf! Alle!", "Rise! All of you!"},
    {"Genug. Knie.", "Enough. Kneel."},
    {"Nein, Mabon. Heute kniet hier keiner.", "No, Mabon. No one kneels here today."},
    {"Alter Mann! Du warst tot! Ich habe dich …", "Old man! You were dead! I …"},
    {"Er hat den Spalt geöffnet, um Tote zu holen. Euch hat er dabei mitgerissen.", "He opened the rift to fetch the dead. It swept you along with it."},
    {"Ich kann euch nicht nach Hause schicken. Nur weiter. Manchmal ist das derselbe Weg.", "I cannot send you home. Only onward. Sometimes that is the same road."},
    {"Dein Platz am Tisch bleibt frei, Brandt.", "Your place at the table will be kept, Brandt."},
    {"Ich hatte mich gerade an das Bett gewöhnt. Los, bevor er zugeht.", "I was just getting used to that bed. Go, before it closes."},
};
constexpr uint32_t SLOTS = 512;
static_assert(sizeof TABLE / sizeof *TABLE < SLOTS * 3 / 4);
uint8_t slots[SLOTS];                   // Nummer in TABLE plus eins

uint32_t mixed(const char *s) {
    uint32_t h = 2166136261u;
    while (*s) h = (h ^ uint8_t(*s++)) * 16777619u;
    return h ^ h >> 13;
}
}  // namespace

const char *tr(const char *s) {
    static bool filled;
    if (!english) return s;
    static_assert(sizeof TABLE / sizeof *TABLE < 255);
    if (!filled) {
        filled = true;
        for (uint32_t k = 0; k < sizeof TABLE / sizeof *TABLE; ++k) {
            uint32_t at = mixed(TABLE[k].de) % SLOTS;
            while (slots[at]) at = (at + 1) % SLOTS;
            slots[at] = uint8_t(k + 1);
        }
    }
    for (uint32_t at = mixed(s) % SLOTS; slots[at]; at = (at + 1) % SLOTS)
        if (!strcmp(TABLE[slots[at] - 1].de, s)) return TABLE[slots[at] - 1].en;
    return s;
}
}
