/* The C reference: the same functions as player/wave.c and display.c, for differential tests. */
#include <stdint.h>
typedef struct WaveSample { int16_t l,r; } WaveSample;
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
void c_spectrum(WaveSample *p)
{
    enum { N=512 };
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
void c_fill_rect(uint16_t *px, int top, int rows, int x, int y, int w, int h, uint16_t c)
{
    int x0=x<0?0:x, x1=x+w>320?320:x+w, y0=y-top<0?0:y-top, y1=y+h-top>rows?rows:y+h-top;
    if (x0>=x1) return;
    uint32_t pair=(uint32_t)c<<16|c;
    for (int r=y0; r<y1; ++r) {
        uint16_t *row=px+r*320+x0;
        int count=x1-x0;
        if ((uintptr_t)row & 2) { *row++=c; count--; }
        for (; count>=2; count-=2) { __builtin_memcpy(row,&pair,4); row+=2; }
        if (count>0) *row=c;
    }
}
