/* What a town sounds like, made here at the start: an engine as high as it turns, wheels on the road, horns. For city.c.
   (c) 2026 Pascal Papara, GPL v3 */
#include <dc/sound/aica_comm.h>
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
enum { ENGINE, ROAD, HORN, MOTORS }; static sfxhnd_t motor[MOTORS]; static int motor_on[2] = { -1, -1 };
static void motor_init(void) {
    static const int length[MOTORS] = { 4096, 16384, 9900 }; for (int n = 0; n < MOTORS; n++) {
        int l = length[n]; int16_t *b = memalign(32, l * 2); motor[n] = SFXHND_INVALID; if (!b) continue; float low = 0, mid = 0; uint32_t r = 5 + n;
        for (int pass = 0; pass < 2; pass++) for (int i = 0; i < l; i++) {      /* twice, so that the end of a loop fits its beginning */
            r = r * 1664525 + 1013904223; float w = (int32_t)r / 2147483648.f, v, t = i / 22050.f, a = 2 * 3.14159265f * i / 4096;
            if (n == ENGINE) { low += (w - low) * .08f; v = .5f * sinf(a * 8) + .42f * sinf(a * 16 + .6f) + .3f * sinf(a * 24 + 1.9f) * (1 + .5f * sinf(a * 4)) + .2f * sinf(a * 40 + .3f) + .14f * sinf(a * 64) + low * .5f; v = v / (1 + fabsf(v) * .6f); }
            else if (n == ROAD) { low += (w - low) * .035f; mid += (low - mid) * .2f; v = mid * 4; }
            else { float e = i < 400 ? i / 400.f : i > l - 1500 ? (l - i) / 1500.f : 1; v = e * .33f * ((sinf(2639 * t) > 0 ? .6f : -.6f) + sinf(2639 * t) + sinf(3318 * t) + (sinf(3318 * t) > 0 ? .5f : -.5f)); }
            b[i] = (int16_t)(v > .95f ? 31000 : v < -.95f ? -31000 : v * 32000);
        }
        motor[n] = snd_sfx_load_raw_buf((char *)b, l * 2, 22050, 16, 1); free(b);
    }
    for (int n = 0; n < 2; n++) if (motor[n] != SFXHND_INVALID && (motor_on[n] = snd_sfx_chn_alloc()) >= 0) { sfx_play_data_t d = { .chn = motor_on[n], .idx = motor[n], .vol = 0, .pan = 128, .loop = 1, .freq = 22050 }; snd_sfx_play_ex(&d); }
}
static void motor_runs(int n, float fast, float loud) {        /* fast: 1 as it was made. Not more often than one can hear */
    static float had[2][2]; if (motor_on[n] < 0 || (fabsf(had[n][0] - fast) < .01f && fabsf(had[n][1] - loud) < .01f)) return; had[n][0] = fast; had[n][1] = loud;
    AICA_CMDSTR_CHANNEL(tmp, cmd, chan); memset(tmp, 0, sizeof tmp); cmd->cmd = AICA_CMD_CHAN; cmd->size = AICA_CMDSTR_CHANNEL_SIZE; cmd->cmd_id = motor_on[n]; chan->cmd = AICA_CH_CMD_UPDATE | AICA_CH_UPDATE_SET_FREQ | AICA_CH_UPDATE_SET_VOL; chan->freq = (uint32_t)(22050 * fast); chan->vol = (int)(loud * 255); snd_sh4_to_aica(tmp, cmd->size);
}
static void motor_horn(float loud, int pan) { if (motor[HORN] != SFXHND_INVALID) snd_sfx_play(motor[HORN], (int)(loud * 255), pan); }
