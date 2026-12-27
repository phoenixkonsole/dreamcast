// Engines, tyres and gears on the sound chip.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#include <kos.h>
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/aica_comm.h>
#include "sound.h"

#define CARS 2                          // kinds of cars at a time
#define VOICES 8                        // 0..3 engines, 4..7 tyres
static sfxhnd_t once[SOUNDS]={ SFXHND_INVALID,SFXHND_INVALID,SFXHND_INVALID },engine[CARS]={ SFXHND_INVALID,SFXHND_INVALID },
  skid[CARS]={ SFXHND_INVALID,SFXHND_INVALID };
static int engine_rate[CARS],skid_rate[CARS],channel[VOICES],on[VOICES];
static float sample_rpm[CARS];

static int rate_of(const char *file)
{
  unsigned char h[28]; file_t f=fs_open(file,O_RDONLY);
  if(f<0)return 22050;
  fs_read(f,h,28); fs_close(f);
  return h[24]|h[25]<<8|h[26]<<16;
}
void sound_init(const char *dir)
{
  static const char *names[]={ "START.WAV","SHIFT.WAV","MISS.WAV" };
  char path[96]; int i;
  snd_init();
  for(i=0;i<SOUNDS;i++)
  {
    snprintf(path,sizeof path,"%s/%s",dir,names[i]);
    once[i]=snd_sfx_load(path);
  }
  for(i=0;i<VOICES;i++)channel[i]=snd_sfx_chn_alloc();
}
void sound_car(int s,const char *folder,float rpm)
{
  char path[128];
  sample_rpm[s]=rpm>100?rpm:5000;
  snprintf(path,sizeof path,"%s/engine.wav",folder);
  engine[s]=snd_sfx_load(path); engine_rate[s]=rate_of(path);
  snprintf(path,sizeof path,"%s/skid.wav",folder);
  skid[s]=snd_sfx_load(path); skid_rate[s]=rate_of(path);
}
void sound_free(void)
{
  int i;
  sound_quiet();
  for(i=0;i<CARS;i++)
  {
    if(engine[i]!=SFXHND_INVALID)snd_sfx_unload(engine[i]);
    if(skid[i]!=SFXHND_INVALID)snd_sfx_unload(skid[i]);
    engine[i]=skid[i]=SFXHND_INVALID;
  }
}

static void voice(int v,sfxhnd_t h,int freq,int volume,int pan)
{
  if(channel[v]<0)return;
  if(volume<4||h==SFXHND_INVALID)
  {
    if(on[v])snd_sfx_stop(channel[v]);
    on[v]=0;
    return;
  }
  if(freq>88200)freq=88200;
  if(freq<1000)freq=1000;
  if(volume>255)volume=255;
  if(pan<0)pan=0;
  if(pan>255)pan=255;
  if(!on[v])
  {
    sfx_play_data_t d={ 0 };
    d.chn=channel[v]; d.idx=h; d.vol=volume; d.pan=pan; d.loop=1; d.freq=freq;
    snd_sfx_play_ex(&d);
    on[v]=1;
  } else
  {
    AICA_CMDSTR_CHANNEL(room,cmd,chan);
    memset(room,0,sizeof room);
    cmd->cmd=AICA_CMD_CHAN; cmd->timestamp=0; cmd->size=AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id=channel[v];
    chan->cmd=AICA_CH_CMD_UPDATE|AICA_CH_UPDATE_SET_FREQ|AICA_CH_UPDATE_SET_VOL|AICA_CH_UPDATE_SET_PAN;
    chan->freq=freq; chan->vol=volume; chan->pan=pan;
    snd_sh4_to_aica(room,cmd->size);
  }
}
void sound_engine(int v,int s,float rpm,int volume,int pan)
{
  voice(v,engine[s],(int)(engine_rate[s]*rpm/sample_rpm[s]),volume,pan);
}
void sound_skid(int v,int s,int volume,int pan){ voice(4+v,skid[s],skid_rate[s],volume,pan); }
void sound_once(int which,int volume,int pan)
{
  if(once[which]!=SFXHND_INVALID)snd_sfx_play(once[which],volume,pan);
}
void sound_quiet(void)
{
  int i;
  for(i=0;i<VOICES;i++)voice(i,SFXHND_INVALID,0,0,128);
}
