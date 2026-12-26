// One position for all 17 strips. Retarget from the last visible position.
static struct {
    uint32_t start, duration;
    int offset, from, phase;
    bool opening;
    Album old;
} reel;

void album_motion(int direction,uint32_t now)
{
    const Album *a=direction ? album_info(0) : NULL;
    if (a) reel.old=*a;
    else reel.old.title[0]=0;
    uint32_t gap=now-reel.start;
    reel.opening=!direction;
    reel.duration=!direction ? 320 : gap<65 ? 60 : gap<155 ? gap : 155;
    reel.start=now;
    int from=direction ? reel.offset+direction*68 : 0;
    reel.from=from>85 ? 85 : from< -85 ? -85 : from;
    reel.phase=0;
}

bool album_moving(void) { return reel.phase<256; }

static void album_frame(uint32_t now)
{
    unsigned age=now-reel.start;
    reel.phase=FERRITE_MOTION && age<reel.duration ? (int)(age*256/reel.duration) : 256;
    reel.offset=rt_mix(reel.from,0,rt_smoothstep(reel.phase));
}

static void album_draw(Canvas *c,const View *v)
{
    int top=c->bounds.y;
    if (!v->count || v->scanning) {
        text(c,14,76,310,10,WHITE,i18n_text(v->scanning ? UI_READING : UI_NO_MUSIC));
        return;
    }
    for (int i=-2;i<=2;i++) {
        if (i && v->count==1) continue;
        int dy=i*68+reel.offset;
        int distance=dy<0 ? -dy : dy;
        int size=distance<68 ? 80-distance*36/68 : 44;
        if (reel.opening) size=size*rt_smoothstep(2*reel.phase-(i ? 112 : 0))/256;
        int x=54-size/2,y=85+dy-size/2;
        if (size<2 || y>=top+STRIP || y+size<=top) continue;
        const uint16_t *src=album_pixels(i);
        if (!src) { box(c,x,y,size,size,LINE); continue; }
        for (int r=top;r<top+STRIP;r++) {
            if (r<y || r>=y+size) continue;
            const uint16_t *row=src+40*((r-y)*40/size);
            Color *out=c->pixels+(r-top)*320+x;
            unsigned step=(40u<<16)/size;
            for (int j=0;j<size;j++) out[j]=row[(j*step)>>16];
        }
        box(c,x,y,size,1,LINE);
        box(c,x,y+size-1,size,1,LINE);
    }
    int t=reel.opening ? (reel.phase-96)*256/160 : 2*reel.phase-256;
    bool old=!reel.opening && t<0 && reel.old.title[0];
    const Album *a=old ? &reel.old : album_info(0);
    int alpha=rt_smoothstep(old ? -t : t);
    if (!a || !alpha) return;
    int x=115+(old ? 1 : -1)*(256-alpha)/16;
    unsigned grey=alpha*31/256;
    Color ink=grey*0x841;
    char n[64];
    if (top<50) {
        number(append(number(n,v->selected+1)," / "),v->count);
        text(c,x,28,312,8,ink,n);
    }
    if (album_moving()) {
        text(c,x,57,312,10,ink,a->title);
        text(c,x,83,312,8,ink,a->artist);
    } else {
        marquee(c,x,57,312,10,WHITE,BLACK,a->title);
        marquee(c,x,83,312,8,WHITE,BLACK,a->artist);
    }
    number(append(append(n,i18n_text(v->artists ? UI_ALBUMS : UI_TRACKS)),": "),a->count);
    text(c,x,116,312,8,ink,n);
    if (v->notice) text(c,110,148,312,8,AMBER,v->notice);
}
