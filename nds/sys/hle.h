/* What hle.c does at once. (c) 2026 Pascal Papara. GPL v3 or later. */
enum { H_OFF = 1, H_ON, H_WAS };
int hle_call(Cpu *c, u32 to, int *words);   /* is this function one of them? */
struct Piece { const u32 *w; u8 n, leaves; void (*does)(Cpu *c, u32 op, u32 pc); };
const struct Piece *hle_piece(Cpu *c, u32 pc, u32 op);
void hle_irq(Cpu *c);                       /* right behind cpu_irq() */
#define PIECES 14
extern const struct Piece hle_pieces[PIECES];
