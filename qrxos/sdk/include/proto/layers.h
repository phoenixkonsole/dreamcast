/* The calls of layers that QRX OS One for Dreamcast has. Layers do not cover each other here. */
#ifndef PROTO_LAYERS_H
#define PROTO_LAYERS_H
#include <exec/types.h>
#include <graphics/clip.h>
#include <graphics/layers.h>
#include <graphics/regions.h>
#ifdef __cplusplus
extern "C" {
#endif
extern struct Library *LayersBase;
struct Layer_Info *NewLayerInfo(void);
void DisposeLayerInfo(struct Layer_Info *li);
struct Layer *CreateUpfrontLayer(struct Layer_Info *li, struct BitMap *bm, LONG x0, LONG y0, LONG x1, LONG y1, LONG flags, struct BitMap *super);
struct Layer *CreateBehindLayer(struct Layer_Info *li, struct BitMap *bm, LONG x0, LONG y0, LONG x1, LONG y1, LONG flags, struct BitMap *super);
LONG DeleteLayer(LONG dummy, struct Layer *l);
struct Layer *WhichLayer(struct Layer_Info *li, LONG x, LONG y);
struct Region *InstallClipRegion(struct Layer *l, struct Region *r);
void LockLayer(LONG dummy, struct Layer *l);
void UnlockLayer(struct Layer *l);
void LockLayerInfo(struct Layer_Info *li);
void UnlockLayerInfo(struct Layer_Info *li);
#ifdef __cplusplus
}
#endif
#endif
