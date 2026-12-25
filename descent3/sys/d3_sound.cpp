#include "d3_sound.h"

#include <algorithm>
#include <cmath>

#include "log.h"
#include "snd_hw.h"
#include "soundload.h"

int lnxsound::InitSoundLib(char, oeApplication *, uint8_t) {
  m_on = shw_Init();
  for (auto &v : m_voice)
    v = Voice{};
  return m_on;
}

void lnxsound::DestroySoundLib() {
  if (m_on) {
    StopAllSounds();
    shw_Close();
  }
  m_on = false;
}

int lnxsound::Slot(int uid) const {
  if (!m_on || uid < 0)
    return -1;
  const int s = uid & 0xff;
  return s < kVoices && m_voice[s].uid == uid && m_voice[s].kind != Voice::Free ? s : -1;
}

void lnxsound::Free(int s) {
  shw_Stop(s);
  m_voice[s] = Voice{};
}

int lnxsound::FindVoice(float volume, int priority) {
  int worst = -1;
  float worstScore = priority * 2.0f * volume;
  for (int i = 0; i < kVoices; i++) {
    Voice &v = m_voice[i];
    if (v.kind == Voice::Sample && !v.paused && !shw_Playing(i))
      Free(i);
    if (v.kind == Voice::Free)
      return i;
    if (v.kind == Voice::Sample) {
      const float score = v.info->priority * 2.0f * std::max(v.left, v.right);
      if (score <= worstScore)
        worst = i, worstScore = score;
    }
  }
  if (worst >= 0)
    Free(worst);
  return worst;
}

int lnxsound::Start(play_information *info, int sound, decltype(Voice::kind) kind) {
  const int s = FindVoice(std::max(info->left_volume, info->right_volume), info->priority);
  if (s < 0)
    return -1;
  bool ok;
  if (kind == Voice::Stream) {
    ok = shw_PlayStream(s, info);
  } else {
    const sound_info &si = Sounds[sound];
    ok = shw_Play(s, si.sample_index, kind == Voice::Loop, si.loop_start, si.loop_end, info->left_volume * si.import_volume,
                  info->right_volume * si.import_volume);
  }
  if (!ok)
    return -1;
  Voice &v = m_voice[s];
  v.kind = kind;
  v.paused = false;
  m_serial = (m_serial + 1) & 0x3fffff;
  v.uid = (m_serial << 8) | s;
  v.sound = sound;
  v.info = info;
  v.left = info->left_volume;
  v.right = info->right_volume;
  return v.uid;
}

void lnxsound::Levels(play_information *info, float volume, float pan) {
  volume = std::clamp(volume, 0.0f, 1.0f);
  pan = std::clamp(pan, -1.0f, 1.0f);
  info->left_volume = info->right_volume = volume;
  if (pan < 0)
    info->right_volume += volume * pan;
  else
    info->left_volume -= volume * pan;
}

void lnxsound::Place(int sound, const pos_state *pos, float &volume, float &pan) const {
  const sound_info &si = Sounds[sound];
  vector dir = *pos->position - m_pos;
  const float dist = vm_NormalizeVector(&dir);
  if (dist >= si.max_distance)
    volume = 0;
  else if (dist > si.min_distance)
    volume *= 1.0f - (dist - si.min_distance) / (si.max_distance - si.min_distance);
  pan = dist < 0.1f ? 0.0f : vm_Dot3Product(dir, m_right);
}

int lnxsound::PlaySound2d(play_information *info, int sound, float volume, float pan, bool looped) {
  if (!m_on || !SoundFiles[Sounds[sound].sample_index].used)
    return -1;
  Levels(info, volume, pan);
  return Start(info, sound, looped ? Voice::Loop : Voice::Sample);
}

int lnxsound::PlayStream(play_information *info) { return m_on ? Start(info, -1, Voice::Stream) : -1; }

void lnxsound::SetListener(pos_state *pos) {
  m_pos = *pos->position;
  m_right = pos->orient->rvec;
}

int lnxsound::PlaySound3d(play_information *info, int sound, pos_state *pos, float volume, bool looped, float) {
  if (!m_on || !Sounds[sound].used)
    return -1;
  float pan;
  Place(sound, pos, volume, pan);
  if (volume <= 0)
    return -1;
  return PlaySound2d(info, sound, volume, pan, looped);
}

void lnxsound::AdjustSound(int uid, float volume, float pan, uint16_t) {
  const int s = Slot(uid);
  if (s >= 0)
    Levels(m_voice[s].info, volume, pan);
}

void lnxsound::AdjustSound(int uid, pos_state *pos, float volume, float) {
  const int s = Slot(uid);
  if (s < 0 || m_voice[s].sound < 0)
    return;
  float pan;
  Place(m_voice[s].sound, pos, volume, pan);
  Levels(m_voice[s].info, volume, pan);
}

void lnxsound::StopAllSounds() {
  for (int i = 0; i < kVoices; i++)
    if (m_voice[i].kind != Voice::Free)
      Free(i);
}

bool lnxsound::IsSoundInstancePlaying(int uid) {
  const int s = Slot(uid);
  if (s < 0)
    return false;
  if (m_voice[s].paused || shw_Playing(s))
    return true;
  Free(s);
  return false;
}

int lnxsound::IsSoundPlaying(int sound) {
  for (auto &v : m_voice)
    if (v.kind != Voice::Free && v.sound == sound && IsSoundInstancePlaying(v.uid))
      return v.uid;
  return -1;
}

void lnxsound::StopSound(int uid, uint8_t how) {
  const int s = Slot(uid);
  if (s < 0)
    return;
  if (how == SKT_STOP_AFTER_LOOP) {
    if (m_voice[s].kind == Voice::Loop) {
      shw_EndLoop(s);
      m_voice[s].kind = Voice::Sample;
    }
    return;
  }
  Free(s);
}

void lnxsound::PauseSound(int uid) {
  const int s = Slot(uid);
  if (s >= 0 && !m_voice[s].paused) {
    m_voice[s].paused = true;
    shw_Pause(s, true);
  }
}
void lnxsound::ResumeSound(int uid) {
  const int s = Slot(uid);
  if (s >= 0 && m_voice[s].paused) {
    m_voice[s].paused = false;
    shw_Pause(s, false);
  }
}
void lnxsound::PauseSounds() {
  for (auto &v : m_voice)
    PauseSound(v.uid);
}
void lnxsound::ResumeSounds() {
  for (auto &v : m_voice)
    ResumeSound(v.uid);
}

bool lnxsound::CheckAndForceSoundDataAlloc(int sound) {
  const int file = Sounds[sound].sample_index;
  return file >= 0 && file < MAX_SOUND_FILES && (!m_on || shw_Load(file));
}

void lnxsound::SoundEndFrame() {
  if (!m_on)
    return;
  for (int i = 0; i < kVoices; i++) {
    Voice &v = m_voice[i];
    if (v.kind == Voice::Free || v.paused)
      continue;
    if (v.left != v.info->left_volume || v.right != v.info->right_volume) {
      v.left = v.info->left_volume;
      v.right = v.info->right_volume;
      const float gain = v.kind == Voice::Stream ? 1.0f : Sounds[v.sound].import_volume;
      shw_Volume(i, v.left * gain, v.right * gain);
    }
  }
  shw_Frame();
}
