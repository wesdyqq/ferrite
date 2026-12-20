#include "player.h"
#include "hal/clock.h"

// Two slow bends in one line. PCM drives their size and speed, never their
// instantaneous phase: a drum hit or a new note cannot flip the curve.
typedef struct Envelope {
    int input, level;  // 0..4096
    uint32_t phase;    // 65536 units per turn
} Envelope;
static Envelope body, detail;
static uint32_t last_ms;

int16_t wave[WAVE_WIDTH];  // signed displacement, 1/16 px

void reset_scope(void)
{
    body = detail = (Envelope){0};
    last_ms = hal_clock_milliseconds();
    for (unsigned x=0; x<WAVE_WIDTH; ++x) wave[x]=0;
}

static int bend(uint32_t phase)
{
    // Interpolate one quarter of a sine in Q10; no float on Cortex-M3.
    static const uint16_t quarter[] = {
        0,100,200,297,392,483,569,650,724,792,851,903,946,980,1004,1019,1024
    };
    unsigned t=phase & 16383;
    if (phase & 16384) t=16383-t;
    unsigned i=t>>10, f=t&1023;
    int value=(quarter[i]*(1024-f)+quarter[i+1]*f+512)>>10;
    return phase & 32768 ? -value : value;
}

static int follow(Envelope *e, int mean, int dt)
{
    // Soft compression with a fixed noise floor. Two cascaded followers
    // ease into changes, including a return to a straight line in silence.
    int target=mean<=24 ? 0 : (mean-24)*4096/(mean-24+1400);
    int tau=target>e->input ? 100 : 160;
    e->input+=(target-e->input)*dt/(tau+dt);
    e->level+=(e->input-e->level)*dt/(100+dt);
    if (!target && e->level<20 && e->input<20) e->level=e->input=0;
    return e->level;
}

void advance_wave(const int16_t *pcm, uint32_t now)
{
    uint32_t elapsed=now-last_ms;
    if (!elapsed) return;
    last_ms=now;
    // Pauses, hidden screens and skipped frames never accumulate a jump.
    int dt=elapsed>25 ? 17 : (int)elapsed;
    int low=0, bass=0, high=0, total=0;
    for (unsigned i=0; i<WAVE_SAMPLES; ++i) {
        int s=pcm[i];
        low+=(s-low)/32;
        int rest=s-low;
        bass+=low<0 ? -low : low;
        high+=rest<0 ? -rest : rest;
        total+=s<0 ? -s : s;
    }
    int a=follow(&body,(total+bass)/WAVE_SAMPLES,dt);
    int b=follow(&detail,high/WAVE_SAMPLES,dt);
    body.phase+=dt*(12+10*a/4096);
    detail.phase+=dt*(7+6*b/4096);
    // Limit the combined crest to 16 px. Ease both ends to zero with a
    // horizontal tangent; the outer columns stay on exactly the same row.
    int broad=(a*200+2048)/4096, fine=(b*56+2048)/4096;
    for (int x=0; x<WAVE_WIDTH; ++x) {
        int d=x<WAVE_WIDTH/2 ? x : WAVE_WIDTH-1-x;
        int taper=d>=96 ? 1024 : d*d*(3*96-2*d)*1024/(96*96*96);
        int y=broad*bend(384*x-body.phase)+fine*bend(704*x+detail.phase);
        wave[x]=(y*taper+(1<<19))>>20;
    }
}
