/* Redline Atlas: words in the language of the player. (c) 2026 Pascal Papara, GPL v3 */
#ifndef RA_LANG_H
#define RA_LANG_H
enum { ENGLISH, GERMAN, NLANG };
extern int lang;
void lang_words(const char *pairs, unsigned bytes);      /* WORDS.BIN: words of a game instead of ours; the text has to stay */
const char *word(const char *s);                         /* s itself, if nothing is known of it. Numbers may stand in it. Good until the fourth call after this one */
#endif
