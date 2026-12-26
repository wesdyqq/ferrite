// Link only into the instrumentation copy of echo_sim.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

extern uint32_t hal_clock_microseconds(void);
extern uint32_t hal_clock_milliseconds(void);
extern void __real_draw_boot(uint32_t);
extern void __real_draw_halt(uint32_t);
extern void __real_draw_view(const void *);
extern bool __real_hal_audio_play(const char *,uint32_t,uint32_t);
extern void __real_sim_input_inject(int,bool,uint32_t);
static uint32_t release;
static void record(const char *event,uint32_t start)
{
    uint32_t now=hal_clock_microseconds();
    fprintf(stderr,"%s %u %u %u\n",event,hal_clock_milliseconds(),now-start,
            release ? now-release : 0);
    release=0;
}
void __wrap_draw_boot(uint32_t age)
{
    uint32_t start=hal_clock_microseconds();
    __real_draw_boot(age);
    record("boot",start);
}
void __wrap_draw_halt(uint32_t age)
{
    uint32_t start=hal_clock_microseconds();
    __real_draw_halt(age);
    record("halt",start);
}
void __wrap_draw_view(const void *view)
{
    uint32_t start=hal_clock_microseconds();
    __real_draw_view(view);
    record("view",start);
}
void __wrap_sim_input_inject(int key,bool pressed,uint32_t ms)
{
    if (!pressed) release=hal_clock_microseconds();
    __real_sim_input_inject(key,pressed,ms);
}
bool __wrap_hal_audio_play(const char *path,uint32_t pos,uint32_t token)
{
    uint32_t start=hal_clock_microseconds();
    bool ok=__real_hal_audio_play(path,pos,token);
    record("play",start);
    return ok;
}
