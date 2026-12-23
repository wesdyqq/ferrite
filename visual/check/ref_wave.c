// The 0.5.0 C visualizer, verbatim but for its header, as the oracle.
#include <stdint.h>
enum { WAVE_WIDTH = 320, WAVE_SAMPLES = 512 };
typedef struct WaveSample { int16_t l,r; } WaveSample;
static uint32_t clock_ms;
uint32_t clock_ms_set(uint32_t v) { return clock_ms = v; }
static uint32_t hal_clock_milliseconds(void) { return clock_ms; }
#define reset_scope c_reset_scope
#define advance_wave c_advance_wave
#define wave c_wave
// One continuous curve through eight octave bands. No free-running phase:
// only changes in the spectrum can move a settled line.
enum { OCTAVES=8, N=WAVE_SAMPLES };
_Static_assert(N==512, "FFT table and octave boundaries assume 512 samples");
static struct { int height, offset; } bands[OCTAVES];
static uint32_t last_ms;
int16_t wave[WAVE_WIDTH];  // signed displacement, 1/16 px

void reset_scope(void)
{
    last_ms=hal_clock_milliseconds();
    for (int i=0; i<OCTAVES; ++i) bands[i].height=bands[i].offset=0;
    for (int x=0; x<WAVE_WIDTH; ++x) wave[x]=0;
}

// Q15 twiddle factors, also used to window the input. No libm on Cortex-M3.
static int sine(unsigned k)
{
    static const int16_t quarter[]={
        0,402,804,1206,1608,2009,2410,2811,3212,3612,4011,4410,4808,5205,5602,5998,
        6393,6786,7179,7571,7962,8351,8739,9126,9512,9896,10278,10659,11039,11417,11793,12167,
        12539,12910,13279,13645,14010,14372,14732,15090,15446,15800,16151,16499,16846,17189,17530,17869,
        18204,18537,18868,19195,19519,19841,20159,20475,20787,21096,21403,21705,22005,22301,22594,22884,
        23170,23452,23731,24007,24279,24547,24811,25072,25329,25582,25832,26077,26319,26556,26790,27019,
        27245,27466,27683,27896,28105,28310,28510,28706,28898,29085,29268,29447,29621,29791,29956,30117,
        30273,30424,30571,30714,30852,30985,31113,31237,31356,31470,31580,31685,31785,31880,31971,32057,
        32137,32213,32285,32351,32412,32469,32521,32567,32609,32646,32678,32705,32728,32745,32757,32765,32767
    };
    unsigned i=k&255;
    int v=quarter[i<=128 ? i : 256-i];
    return k&256 ? -v : v;
}

static void spectrum(WaveSample *p)
{
    // Periodic Hann, one guard bit for complex input, then bit reversal.
    for (unsigned i=0; i<N; ++i) {
        int w=32767-sine(i+N/4);
        p[i].l=(p[i].l*w+65536)>>17;
        p[i].r=(p[i].r*w+65536)>>17;
    }
    for (unsigned i=1,j=0; i<N; ++i) {
        unsigned bit=N/2;
        while (j&bit) { j^=bit; bit>>=1; }
        j^=bit;
        if (j>i) { WaveSample t=p[j]; p[j]=p[i]; p[i]=t; }
    }
    // In-place FFT of L+iR. Scale each stage by 1/2.
    for (int half=1; half<N; half*=2) {
        int stride=N/(2*half);
        for (int j=0; j<half; ++j) {
            int c=sine(j*stride+N/4), s=sine(j*stride);
            for (int i=j; i<N; i+=2*half) {
                WaveSample b=p[i+half];
                int re=c*b.l+s*b.r, im=c*b.r-s*b.l;
                int a=p[i].l*32768+32768, d=p[i].r*32768+32768;
                p[i]=(WaveSample){(a+re)>>16,(d+im)>>16};
                p[i+half]=(WaveSample){(a-re)>>16,(d-im)>>16};
            }
        }
    }
}

static unsigned power(WaveSample v)
{
    return v.l*v.l+v.r*v.r;
}

static int magnitude(unsigned energy)
{
    unsigned root=0;
    for (unsigned bit=32768; bit; bit>>=1) {
        unsigned trial=root+bit;
        if (trial*trial<=energy) root=trial;
    }
    return root;
}

static int approach(int diff,int dt,int tau)
{
    int step=(diff*dt+(diff<0 ? -1 : 1)*((dt+tau)/2))/(dt+tau);
    return step ? step : (diff>0)-(diff<0);
}

void advance_wave(WaveSample *pcm,uint32_t now)
{
    uint32_t elapsed=now-last_ms;
    if (!elapsed) return;
    last_ms=now;
    int dt=elapsed>25 ? 17 : (int)elapsed;
    spectrum(pcm);
    int x0=0, y0=0, x=0;
    for (int i=0, k=1; i<=OCTAVES; ++i) {
        int x1=(WAVE_WIDTH-1)*16, y1=0;
        if (i<OCTAVES) {
            int first=k, end=2<<i;
            unsigned energy=0, moment=0;
            for (; k<=end; ++k) {
                // Sum opposite bins: L and R contribute even in antiphase.
                unsigned e=power(pcm[k]);
                if (k!=N/2) e+=power(pcm[N-k]);
                energy+=e;
                moment+=(e>>5)*(k-first);
            }
            // Energy controls height, spectral centroid nudges the crest
            // within its band. Compensate for quieter upper octaves.
            int m=magnitude(energy)-18;
            int level=m>0 ? 256*m/(m+1400-135*i) : 0;
            int delta=approach(level-bands[i].height,dt,level>bands[i].height ? 30 : 85);
            int limit=dt<17 ? dt*7/4 : 29;
            bands[i].height+=delta>limit ? limit : delta<-limit ? -limit : delta;
            int offset=0;
            if (m>20) {
                unsigned mean=moment/(end-first);
                offset=(int)(mean*160/(energy>>5))-80;
            }
            bands[i].offset+=approach(offset-bands[i].offset,dt,90);
            x1=x1*(i+1)/(OCTAVES+1)+bands[i].offset;
            y1=(i&1) ? -bands[i].height : bands[i].height;
        }
        // Cubic interpolation with flat tangents, including both anchors.
        for (; x*16<=x1; ++x) {
            int t=(x*16-x0)*512/(x1-x0);
            int w=t*t*(1536-2*t)>>17;
            wave[x]=y0+(((y1-y0)*w+512)>>10);
        }
        x0=x1;
        y0=y1;
    }
    // Each LCD column also covers its predecessor. Pin both samples
    // contributing to the final pixel even at full treble amplitude.
    wave[WAVE_WIDTH-2]=0;
}
int c_band(int i, int field) { return field ? bands[i].offset : bands[i].height; }
