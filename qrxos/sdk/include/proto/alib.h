/* The calls of alib that QRX OS One for Dreamcast has. */
#ifndef PROTO_ALIB_H
#define PROTO_ALIB_H
#include <exec/types.h>
#include <exec/lists.h>
#include <exec/ports.h>
#include <exec/io.h>
#ifdef __cplusplus
extern "C" {
#endif
void NewList(struct List *l);
struct MsgPort *CreatePort(CONST_STRPTR name, LONG pri);
void DeletePort(struct MsgPort *p);
struct IORequest *CreateExtIO(struct MsgPort *p, ULONG size);
void DeleteExtIO(struct IORequest *io);
#ifdef __cplusplus
}
#endif
#endif
