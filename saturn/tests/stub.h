/* A machine without a disc, picture or sound, for tests of its processors on the Dreamcast. */
#pragma once
VideoInterface_struct *VIDCoreList[] = { &VIDDummy, NULL };
CDInterface *CDCoreList[] = { &SaturnDisc, NULL };
PerInterface_struct *PERCoreList[] = { &PERDummy, NULL };
M68K_struct *M68KCoreList[] = { &M68KC68K, NULL };
void YuiSwapBuffers(void) { }
void YuiErrorMsg(const char *s) { printf("error: %s\n", s); }
u8 *saturn_ram(void) { return memalign(0x100000, 0x200000); }
void voice_init(void) { } void voice_exit(void) { } void voice_stop(int n) { } void voice_ended(int n) { }
void voice_key_on(int n, const u16 *s) { } void voice_key_off(int n) { } void voice_reg(int n, int r, const u16 *s) { }
void voice_master(int v) { } void voice_frame(void) { }
int disc_open(DiscIndex *d) { memcpy(d->id, "SAT1", 4); d->tracks = 1; d->size = 2048; d->track[0].control = 0x41; d->track[0].number = 1; return 0; }
int disc_data(u32 n, void *to) { memset(to, 0, 2048); return 1; }
void disc_ahead(u32 n) { } void disc_music(const DiscTrack *t, u32 fad, u32 end) { } void disc_music_stop(void) { } int disc_tray(void) { return 0; }
/* there is no program on this disc, so the start always fails after the machine is complete */
static int platform_start(void) { saturn_init(1, -1); return !Vdp2Regs || !SmpcRegs; }
