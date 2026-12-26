// Single 112px or 64px output. The first JPEG plane aliases the unpublished RGB565
// destination. The other two share the arena with PNG's inflate window.
#include "image/cover_image.h"
#include <string.h>

extern void art_checkpoint(void);
// The single media coroutine serializes all decoder calls.
static unsigned N;
#define CELLS (N*N)

bool cover_grid_init(CoverGrid *g,uint32_t w,uint32_t h)
{
    if (!w || !h || w>COVER_GRID_LIMIT || h>COVER_GRID_LIMIT) return false;
    g->span=w<h?w:h;
    g->start_x=(w-g->span)/2;
    g->start_y=(h-g->span)/2;
    for (unsigned i=0;i<3;++i)
        if (g->plane[i]) memset(g->plane[i],0,CELLS*2);
    return true;
}

bool cover_grid_touches(const CoverGrid *g,CoverRect r)
{
    return r.x+r.width>g->start_x && r.x<g->start_x+g->span &&
           r.y+r.height>g->start_y && r.y<g->start_y+g->span;
}

void cover_grid_set_sampling(CoverGrid *g,uint32_t channel,uint32_t w,uint32_t h)
{
    (void)g; (void)channel; (void)w; (void)h;
}

// Area filter after scaled IDCT, accumulating progressive scans in Q6.
static unsigned edge(unsigned x,unsigned start,unsigned span)
{
    return x<=start ? 0 : x>=start+span ? N*512 : (x-start)*(N*512)/span;
}

void cover_grid_add(CoverGrid *g,uint32_t channel,CoverRect r,int32_t value)
{
    unsigned left=edge(r.x,g->start_x,g->span), right=edge(r.x+r.width,g->start_x,g->span);
    unsigned top=edge(r.y,g->start_y,g->span), bottom=edge(r.y+r.height,g->start_y,g->span);
    for (unsigned y=top;y<bottom;) {
        unsigned b=(y|511u)+1;
        if (b>bottom) b=bottom;
        for (unsigned x=left;x<right;) {
            unsigned a=(x|511u)+1;
            if (a>right) a=right;
            int16_t *p=g->plane[channel]+(y/512)*N+x/512;
            int sum=*p+((value*(int)((a-x)*(b-y))+2048)>>12);
            *p=(int16_t)(sum<-32768?-32768:sum>32767?32767:sum);
            x=a;
        }
        y=b;
    }
}

static unsigned clip(int x) { return x<0 ? 0 : x>255 ? 255 : (unsigned)x; }
static uint16_t rgb(int r,int g,int b)
{
    return (uint16_t)(((clip(r)>>3)<<11)|((clip(g)>>2)<<5)|(clip(b)>>3));
}

// PNG delivers whole pixels, possibly in Adam7 order. Each destination
// centre belongs to exactly one pass, so no additional frame is needed.
static unsigned centre(unsigned x,unsigned span)
{
    return (x*(2*N)+span-1)/(2*span);
}

void cover_grid_row_pixel(CoverGrid *g,uint32_t x,const int32_t *v,uint32_t channels)
{
    unsigned y=g->y-g->start_y;
    x-=g->start_x;
    unsigned bottom=centre(y+1,g->span),right=centre(x+1,g->span);
    uint16_t pixel=rgb(v[0],channels==1?v[0]:v[1],channels==1?v[0]:v[2]);
    for (unsigned j=centre(y,g->span);j<bottom;++j)
        for (unsigned i=centre(x,g->span);i<right;++i)
            ((uint16_t *)g->plane[0])[j*N+i]=pixel;
}
void cover_grid_row_finish(CoverGrid *g,uint32_t y,uint32_t channels)
{
    (void)g; (void)y; (void)channels;
}

CoverImageResult cover_image_decode(ImageSource source,void *memory,uint32_t size,
                                    uint16_t *full,uint16_t *half)
{
    N=half ? 64 : COVER_GRID_SIZE;
    ImageArena arena=image_arena_make(memory,size);
    ImageReader reader;
    CoverGrid grid={.plane={(int16_t *)full,0,0}};
    CoverImage image={.grid=&grid};
    if (!image_reader_init(&reader,source,&arena)) return COVER_IMAGE_NO_MEMORY;
    if (image_reader_peek(&reader,0)==0x89) return png_decode(&reader,&arena,&image);
    if (image_reader_peek(&reader,0)!=0xff) return COVER_IMAGE_UNSUPPORTED;
    for (unsigned i=1;i<3;++i) {
        grid.plane[i]=image_arena_take(&arena,CELLS*2);
        if (!grid.plane[i]) return COVER_IMAGE_NO_MEMORY;
    }
    CoverImageResult result=jpeg_decode(&reader,&arena,&image);
    if (result!=COVER_IMAGE_OK) return result;
    for (unsigned i=0;i<CELLS;++i) {
        if (!(i%256)) art_checkpoint();
        int a=(grid.plane[0][i]+32)>>6, b=(grid.plane[1][i]+32)>>6, c=(grid.plane[2][i]+32)>>6;
        if (image.color==COVER_COLOR_YCBCR) {
            b-=128; c-=128;
            full[i]=rgb(a+((359*c)>>8),a-((88*b+183*c)>>8),a+((454*b)>>8));
        } else full[i]=image.color==COVER_COLOR_GRAY ? rgb(a,a,a) : rgb(a,b,c);
    }
    return COVER_IMAGE_OK;
}
