#pragma once
/*
 * Intro videos (popcap_logo.mp4, then optionally soe_logo.mp4) played with SceAvPlayer before the game (and vitaGL) is started.
 *
 *   intro_video_play()     blocks until the videos have played to the end (returns 0), or returns <0 if one could not be played
 *                          (missing/unreadable file etc.) so the game carries on.
 *   intro_video_release()  frees the display buffers. intro_video_play() already calls this, so no CDRAM is held when vitaGL starts.
 *
 * Put the two files in ux0:data/bookworm-classic/movies/ (or bundle them: vita/movies/popcap_logo.mp4 and soe_logo.mp4 go into the VPK). Missing files are skipped.
 * loader.cfg: skip_intro=1 turns the videos off; intro_volume, intro_audio_buffer, intro_bgm as in the Zuma / Insaniquarium loaders.
 */
#define INTRO_VIDEO_PATH      "app0:USRDIR/movies/popcap_logo.mp4"
#define INTRO_VIDEO_PATH_ALT  "ux0:data/bookworm-classic/movies/popcap_logo.mp4"
/* Second video, played right after the first. Optional: skipped if the file is not there. */
#define INTRO_VIDEO2_PATH     "app0:USRDIR/movies/soe_logo.mp4"
#define INTRO_VIDEO2_PATH_ALT "ux0:data/bookworm-classic/movies/soe_logo.mp4"

#ifdef __cplusplus
extern "C" {
#endif
int  intro_video_play(void);
void intro_video_release(void);
extern int g_intro_bgm;      /* 1 = intro audio on the BGM port (loader.cfg intro_bgm=) */
extern int g_intro_audio_buffer; /* ms of audio allowed to queue ahead of the speaker, loader.cfg intro_audio_buffer= (100-700) */
extern int g_intro_volume;   /* 0-100, set from loader.cfg (intro_volume=) */
#ifdef __cplusplus
}
#endif
