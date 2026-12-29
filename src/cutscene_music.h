/* Local, non-looping music overlay. Never changes a world's music choice. */
#ifndef CUTSCENE_MUSIC_H
#define CUTSCENE_MUSIC_H
#ifdef __cplusplus
extern "C" {
#endif

void cutscene_music_begin(const char *filename, unsigned long offset_ms);
void cutscene_music_gain(float gain);
void cutscene_music_fade(unsigned long duration_ms);
void cutscene_music_end(void);

#ifdef __cplusplus
}
#endif
#endif
