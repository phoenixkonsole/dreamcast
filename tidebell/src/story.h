/* What people say. English, then German. Everything here is written for this game. (c) 2026 Pascal Papara, GPL v3 */
#define I P_ILKA
static const Line oda_first[] = {
    { P_ODA, { "You came over the causeway? Without the bell? Then you were lucky, girl.", "Du bist über den Damm gekommen? Ohne die Glocke? Da hast du Glück gehabt, Mädchen." } },
    { I, { "I am Ilka Varn. I tune bells. Your letter said yours had gone quiet.", "Ich bin Ilka Varn. Ich stimme Glocken. In eurem Brief stand, eure sei verstummt." } },
    { P_ODA, { "Quiet! Someone climbed up and took the clapper out. Three nights ago. Since then nobody knows when the sea is coming.", "Verstummt! Jemand ist hinaufgestiegen und hat den Klöppel gestohlen. Vor drei Nächten. Seitdem weiß keiner mehr, wann das Meer kommt." } },
    { P_ODA, { "Go up to Bram, the keeper. North over the square, then follow the path up the hill.", "Geh hinauf zu Bram, dem Wärter. Nach Norden über den Platz, dann den Weg den Hügel hoch." } } };
static const Line oda_salt[] = {
    { P_ODA, { "Salt has patience. The tide has none. Twice a day it comes, twice it goes.", "Salz hat Geduld. Die Flut hat keine. Zweimal am Tag kommt sie, zweimal geht sie." } } };
static const Line oda_wreck[] = {
    { P_ODA, { "The wreck in the east? You reach it on foot around noon and around midnight. If you dawdle, you stay there.", "Das Wrack im Osten? Zu Fuß kommst du um Mittag und um Mitternacht hin. Wer trödelt, bleibt dort." } } };
static const Line oda_end[] = {
    { P_ODA, { "I heard it down at the pans. I put the rake away and just stood there. Thank you, Ilka.", "Ich habe sie unten an den Becken gehört. Ich habe den Rechen weggelegt und nur dagestanden. Danke, Ilka." } } };
static const Line bram_early[] = { { P_BRAM, { "A visitor? Speak to Oda first. She decides who climbs this tower.", "Besuch? Sprich erst mit Oda. Sie bestimmt, wer auf diesen Turm steigt." } } };
static const Line bram_first[] = {
    { P_BRAM, { "Forty years I rang her. Now I pull the rope and hear nothing but my own shoulder.", "Vierzig Jahre habe ich sie geläutet. Jetzt ziehe ich am Seil und höre nur meine Schulter." } },
    { I, { "Did you see who it was?", "Hast du gesehen, wer es war?" } },
    { P_BRAM, { "I was asleep. But Jory never sleeps when he should. Ask the boy. Mornings he is on the meadow, after noon at the cove.", "Ich habe geschlafen. Aber Jory schläft nie, wenn er soll. Frag den Jungen. Morgens ist er auf der Wiese, nach Mittag an der Bucht." } },
    { P_BRAM, { "And look: the rope is cut as well. Whoever it was did not want her mended soon.", "Und sieh her: Das Seil ist auch durchgeschnitten. Wer immer es war, sie sollte lange schweigen." } } };
static const Line bram_wait[] = { { P_BRAM, { "No clapper, no rope, no bell. I will be here. Where else?", "Kein Klöppel, kein Seil, keine Glocke. Ich bin hier. Wo sonst?" } } };
static const Line bram_tune[] = {
    { I, { "The clapper, and a new rope. May I?", "Der Klöppel und ein neues Seil. Darf ich?" } },
    { P_BRAM, { "She has been hanging still for days, she will be out of tune. I strike the small bells, you answer. Ready?", "Sie hing tagelang still, sie wird verstimmt sein. Ich schlage die kleinen Glocken an, du antwortest. Bereit?" } } };
static const Line bram_end[] = { { P_BRAM, { "Hear that? She sounds younger than I do. She always did.", "Hörst du? Sie klingt jünger als ich. Das tat sie immer." } } };
static const Line jory_early[] = { { P_JORY, { "I am not allowed to talk to strangers. Are you still a stranger?", "Ich darf nicht mit Fremden reden. Bist du noch fremd?" } } };
static const Line jory_meadow[] = {
    { P_JORY, { "The night of the bell? Maybe I saw something. Maybe I tell you.", "Die Nacht mit der Glocke? Vielleicht habe ich was gesehen. Vielleicht sage ich es dir." } },
    { P_JORY, { "But only if you can skip stones better than me. After noon, at the cove. The wind is right then!", "Aber nur, wenn du Steine besser hüpfen lässt als ich. Nach Mittag, an der Bucht. Da stimmt der Wind!" } } };
static const Line jory_cove[] = { { P_JORY, { "Five hops, that is my record. If you make six, I tell you everything. Do you dare?", "Fünf Hüpfer, das ist mein Rekord. Schaffst du sechs, erzähle ich dir alles. Traust du dich?" } } };
static const Line jory_tells[] = {
    { P_JORY, { "Six! How did you do that? Fine. A promise is a promise.", "Sechs! Wie hast du das gemacht? Na gut. Versprochen ist versprochen." } },
    { P_JORY, { "There was a lantern. It went from the tower down to the sandbank and over to the old wreck. And it clinked, like iron.", "Da war eine Laterne. Sie ging vom Turm zur Sandbank hinunter und hinüber zum alten Wrack. Und es klirrte, wie Eisen." } },
    { I, { "The wreck in the east. And one only gets there at ebb.", "Das Wrack im Osten. Und dorthin kommt man nur bei Ebbe." } } };
static const Line jory_again[] = { { P_JORY, { "Again? I have been practising!", "Noch mal? Ich habe geübt!" } } };
static const Line jory_chat[] = { { P_JORY, { "Did you know that sea glass is old bottles? The sea grinds them for a hundred years.", "Weißt du, dass Meerglas alte Flaschen sind? Das Meer schleift sie hundert Jahre lang." } } };
static const Line senna_early[] = { { P_SENNA, { "Mind the strands. A good rope begins with nobody stepping on it.", "Pass auf die Litzen auf. Ein gutes Seil fängt damit an, dass keiner drauftritt." } } };
static const Line senna_rope[] = {
    { I, { "Senna, I need a rope for the bell. Thirty paces.", "Senna, ich brauche ein Seil für die Glocke. Dreißig Schritt." } },
    { P_SENNA, { "It is finished. I started it the morning after. Someone would come and hang her up again, I thought.", "Es ist fertig. Ich habe am Morgen danach angefangen. Irgendwer kommt und hängt sie wieder auf, dachte ich." } },
    { P_SENNA, { "Corvin is my brother. Be kind to him when it is over. The sea took his ship, and nobody rang for him that night.", "Corvin ist mein Bruder. Sei gut zu ihm, wenn es vorbei ist. Das Meer nahm ihm sein Schiff, und in jener Nacht hat niemand für ihn geläutet." } } };
static const Line senna_end[] = { { P_SENNA, { "He came to supper yesterday. The first time in two years. He even did the dishes.", "Er kam gestern zum Essen. Das erste Mal seit zwei Jahren. Er hat sogar abgewaschen." } } };
static const Line tove_early[] = { { P_TOVE, { "The fish do not care about the bell. I do. I would like to come home in the dark.", "Den Fischen ist die Glocke egal. Mir nicht. Ich möchte auch im Dunkeln heimkommen." } } };
static const Line tove_teach[] = {
    { P_TOVE, { "Going to the wreck, are you? Take a stave. On this island people argue with wood.", "Zum Wrack willst du? Nimm einen Stab mit. Auf dieser Insel streitet man mit Holz." } },
    { P_TOVE, { "Look where I hold mine. Strike where it is not. And when I swing, parry. Shall we practise?", "Schau, wo ich meinen halte. Schlag dorthin, wo er nicht ist. Und wenn ich aushole, wehr ab. Wollen wir üben?" } } };
static const Line tove_again[] = { { P_TOVE, { "Another round with the staves?", "Noch eine Runde mit den Stäben?" } } };
static const Line tove_won[] = { { P_TOVE, { "Ow. Good! You read the stave and not the face. That is the whole art.", "Au. Gut! Du liest den Stab und nicht das Gesicht. Das ist die ganze Kunst." } } };
static const Line tove_lost[] = { { P_TOVE, { "You struck where my stave was. Wait, watch, then hit. Come back any time.", "Du hast dorthin geschlagen, wo mein Stab war. Warten, schauen, dann schlagen. Komm jederzeit wieder." } } };
static const Line pim_first[] = { { P_PIM, { "Welcome to the Dry Sock! Soup is hot, beds are soft. Will you sleep until morning?", "Willkommen in der Trockenen Socke! Suppe heiß, Betten weich. Willst du bis zum Morgen schlafen?" } } };
static const Line pim_glass[] = {
    { P_PIM, { "Twelve pieces of sea glass! All of them! My window will look like the bottom of the sea.", "Zwölf Stück Meerglas! Alle! Mein Fenster wird aussehen wie der Meeresgrund." } },
    { P_PIM, { "Take my wife's festival coat for it. She says red suits people who climb towers.", "Nimm dafür den Festmantel meiner Frau. Sie sagt, Rot steht Leuten, die auf Türme steigen." } } };
static const Line corvin_first[] = {
    { P_CORVIN, { "Turn round. The water will not wait for you, and nor will I.", "Kehr um. Das Wasser wartet nicht auf dich, und ich auch nicht." } },
    { I, { "You have the clapper, Corvin. People will drown.", "Du hast den Klöppel, Corvin. Es werden Menschen ertrinken." } },
    { P_CORVIN, { "People did drown. Four of them, my crew. That night the bell was silent, and nobody ever asked why. Now they shall all hear how silence sounds.", "Es sind Menschen ertrunken. Vier, meine Mannschaft. In jener Nacht schwieg die Glocke, und keiner hat je gefragt, warum. Jetzt sollen alle hören, wie Stille klingt." } },
    { P_CORVIN, { "If you want it, take up your stave.", "Wenn du ihn willst, heb deinen Stab." } } };
static const Line corvin_lost[] = { { P_CORVIN, { "Go home, bell-tuner. Or try again?", "Geh nach Hause, Glockenstimmerin. Oder noch ein Versuch?" } } };
static const Line corvin_won[] = {
    { P_CORVIN, { "Enough. Enough. I am so tired of being angry.", "Genug. Genug. Ich bin so müde vom Zorn." } },
    { I, { "I will tune her so that she carries out to the open sea. For the next crew. And I will ask why, in front of everyone.", "Ich stimme sie so, dass man sie bis aufs offene Meer hört. Für die nächste Mannschaft. Und ich werde fragen, warum. Vor allen." } },
    { P_CORVIN, { "Here is the clapper. The rope I cut, that I cannot give back. My sister Senna makes the best.", "Hier ist der Klöppel. Das Seil habe ich durchgeschnitten, das kann ich nicht zurückgeben. Meine Schwester Senna macht die besten." } } };
static const Line corvin_after[] = { { P_CORVIN, { "The rope walk is by the road east of the square. Tell her... no. I will tell her myself.", "Die Seilerei liegt an der Straße östlich vom Platz. Sag ihr ... nein. Ich sage es ihr selbst." } } };
static const Line corvin_end[] = { { P_CORVIN, { "Bram told me. He had a fever that night, and was ashamed for two years. We rang her together today.", "Bram hat es mir gesagt. Er lag in jener Nacht im Fieber und hat sich zwei Jahre geschämt. Heute haben wir sie zusammen geläutet." } } };
#undef I
