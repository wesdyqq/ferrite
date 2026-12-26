#include "player.h"
#include "hal/input.h"

typedef struct Press {
    uint32_t start, next;
    unsigned context;
    bool down, fired, second;
} Press;
static Press keys[KEY_COUNT];
static unsigned pending;
static uint32_t released, volume_at;

void keys_reset(void)
{
    for (unsigned i = 0; i < KEY_COUNT; ++i) keys[i] = (Press){0};
    pending = KEY_COUNT;
}

static void emit(unsigned key, Press *p, unsigned gesture, uint32_t now)
{
    enum Command cmd = command(p->context, key, gesture);
    if (cmd == VOLUME_MENU || cmd == QUIETER || cmd == LOUDER) volume_at = now;
    act(cmd);
}

static void expire(uint32_t now)
{
    bool waiting = pending != KEY_COUNT;
    enum Command cmd = expire_key(waiting, key_context()==3, keys[0].down || keys[1].down,
                                  now-(waiting ? released : volume_at));
    if (cmd == VOLUME_MENU) {
        pending = KEY_COUNT;
        volume_at = now;
    }
    if (cmd) act(cmd);
}

static void transition(HalKeyTransition t)
{
    unsigned k = t.key;
    if (k >= KEY_COUNT) return;
    expire(t.time_ms);
    Press *p = &keys[k];
    if (t.pressed) {
        if (p->down) return;
        bool second = pending != KEY_COUNT && tap_action(pending == k, t.time_ms-released);
        if (pending != KEY_COUNT && !second && k < 2) {
            volume_at = t.time_ms;
            act(VOLUME_MENU);
        }
        pending = KEY_COUNT;
        if (k >= 2 && key_context() == 3) {
            // Consume the entire physical press, including repeats and release.
            *p = (Press){.down=true, .fired=true};
            keys[0] = keys[1] = (Press){0};
            act(CLOSE_VOLUME);
            return;
        }
        *p = (Press){.down=true, .start=t.time_ms, .context=key_context(), .second=second};
        if (k==KEY_PLAY) play_pressed();
    } else if (p->down) {
        p->down = false;
        if (p->fired) return;
        if (long_press(k, t.time_ms-p->start)) emit(k, p, 1, t.time_ms);
        else if (k < 2 && p->context == 2 && !p->second) {
            pending = k;
            released = t.time_ms;
        } else emit(k, p, p->second ? 2 : 0, t.time_ms);
    }
}

void keys_step(uint32_t now)
{
    HalKeyTransition t;
    while (hal_input_next_transition(&t)) transition(t);
    expire(now);
    for (unsigned k = 0; k < KEY_COUNT; ++k) {
        Press *p = &keys[k];
        uint32_t age = now-p->start;
        if (!p->down || !long_press(k, age)) continue;
        if (p->fired && (k >= 2 || age < p->next || key_context() != p->context)) continue;
        p->fired = true;
        p->next = age + repeat_ms(p->context, age);
        emit(k, p, 1, now);
    }
}
