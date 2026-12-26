// The low level sound system of the port. It keeps the voices and works out
// volume and pan; snd_hw.h (AICA or a silent stand-in) makes the noise.
#pragma once
#include "application.h"
#include "ssl_lib.h"

class lnxsound final : public llsSystem {
public:
  void SetSoundCard(const char *) override {}
  int InitSoundLib(char mixer_type, oeApplication *sos, uint8_t max_sounds_played) override;
  void DestroySoundLib() override;
  bool LockSound(int) override { return false; }
  bool UnlockSound(int) override { return false; }
  bool SetSoundQuality(char) override { return true; }
  char GetSoundQuality() override { return SQT_NORMAL; }
  bool SetSoundMixer(char) override { return true; }
  char GetSoundMixer() override { return SOUND_MIXER_SOFTWARE_16; }
  int PlaySound2d(play_information *info, int sound, float volume, float pan, bool looped) override;
  int PlayStream(play_information *info) override;
  void SetListener(pos_state *pos) override;
  int PlaySound3d(play_information *info, int sound, pos_state *pos, float volume, bool looped, float) override;
  void AdjustSound(int uid, float volume, float pan, uint16_t) override;
  void AdjustSound(int uid, pos_state *pos, float volume, float) override;
  void StopAllSounds() override;
  bool IsSoundInstancePlaying(int uid) override;
  int IsSoundPlaying(int sound) override;
  void StopSound(int uid, uint8_t how) override;
  void PauseSounds() override;
  void ResumeSounds() override;
  void PauseSound(int uid) override;
  void ResumeSound(int uid) override;
  bool CheckAndForceSoundDataAlloc(int sound) override;
  void SoundStartFrame() override {}
  void SoundEndFrame() override;
  bool SetGlobalReverbProperties(float, float, float) override { return false; }
  void SetEnvironmentValues(const t3dEnvironmentValues *) override {}
  void GetEnvironmentValues(t3dEnvironmentValues *) override {}
  void SetEnvironmentToggles(const t3dEnvironmentToggles *) override {}
  void GetEnvironmentToggles(t3dEnvironmentToggles *) override {}

private:
  struct Voice {
    enum { Free, Sample, Loop, Stream } kind = Free;
    bool paused = false;
    int uid = -1;
    int sound = -1;
    float left = 0, right = 0; // as last sent to the hardware
    play_information *info = nullptr;
  };
  static constexpr int kVoices = 32;
  Voice m_voice[kVoices];
  bool m_on = false;
  int m_serial = 0;
  vector m_pos{}, m_right{};

  int Slot(int uid) const;
  int FindVoice(float volume, int priority);
  int Start(play_information *info, int sound, decltype(Voice::kind) kind);
  void Free(int slot);
  void Place(int sound, const pos_state *pos, float &volume, float &pan) const;
  static void Levels(play_information *info, float volume, float pan);
};
