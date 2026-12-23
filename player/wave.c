#include "player.h"
#include "visual.h"
#include "hal/clock.h"

// The spectrum, the eight octave bands and the curve are visual/src/wave.rt.
static int32_t bands[16];
static uint32_t last_ms;
int16_t wave[WAVE_WIDTH];  // signed displacement, 1/16 px

void reset_scope(void)
{
    last_ms=hal_clock_milliseconds();
    for (int i=0; i<16; ++i) bands[i]=0;
    for (int x=0; x<WAVE_WIDTH; ++x) wave[x]=0;
}

void advance_wave(WaveSample *pcm,uint32_t now)
{
    uint32_t elapsed=now-last_ms;
    if (!elapsed) return;
    last_ms=now;
    // WaveSample is two int16 fields, so the buffer is 1024 interleaved samples in place.
    _Static_assert(sizeof(WaveSample) == 4, "interleaved L/R");
    rt_advance((int16_t *)pcm,2*WAVE_SAMPLES,bands,16,wave,WAVE_WIDTH,elapsed);
}
