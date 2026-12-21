#include "player.h"
#include "hal/clock.h"
#include <string.h>

// The module owns pairing and SBC transmission. Keep stable address snapshots:
// its six-slot scan FIFO can shift while the user is choosing a row.
static HalBluetoothDevice nearby[HAL_BLUETOOTH_DEVICE_CAPACITY], target;
static unsigned found;
static HalBluetoothState previous;
static bool suspended, searching, connecting, routed, refresh, restarting, scanned, fresh;
static bool confirming, failed, holding;
static uint32_t restart_at, confirm_at, hold_at, hold_token;

static bool same(const HalBluetoothDevice *a,const HalBluetoothDevice *b)
{
    return !memcmp(a->address,b->address,sizeof a->address);
}

static unsigned find(const HalBluetoothDevice *list,unsigned count,const HalBluetoothDevice *d)
{
    unsigned i=0;
    while (i<count && !same(list+i,d)) ++i;
    return i;
}

static void remember(const HalBluetoothDevice *device)
{
    unsigned i=find(prefs.paired,prefs.bt_count,device);
    if (i==prefs.bt_count && i<BT_SAVED) ++prefs.bt_count;
    if (i==BT_SAVED) --i;
    memmove(prefs.paired+1,prefs.paired,i*sizeof *device);
    prefs.paired[0]=*device;
    prefs.paired[0].name[sizeof device->name-1]=0;
    settings_changed();
}

static void stop(void)
{
    if (routed) hal_audio_pause();
    hal_bluetooth_set_power(false);
    routed=searching=connecting=restarting=scanned=false;
    confirming=failed=holding=false;
    previous=HAL_BLUETOOTH_OFF;
    found=0;
    refresh=true;
}

void bt_start(void)
{
    suspended=false;
    if (!prefs.bt_on) return;
    hal_bluetooth_set_power(true);
    fresh=true;
    if (prefs.bt_count) {
        target=prefs.paired[0];
        connecting=true;
    }
}

void bt_suspend(void)
{
    if (prefs.bt_on && !suspended) stop();
    suspended=true;
}

void bt_wake(void)
{
    if (suspended) bt_start();
}

void bt_leave(void)
{
    searching=scanned=false;
    found=0;
    if (hal_bluetooth_status()->state==HAL_BLUETOOTH_SCANNING) hal_bluetooth_stop_scan();
}

unsigned bt_count(void) { return prefs.bt_on ? 2+prefs.bt_count+found : 1; }

static const HalBluetoothDevice *row(unsigned i)
{
    i-=2;
    return i<prefs.bt_count ? prefs.paired+i : nearby+(i-prefs.bt_count);
}

bool bt_linked(unsigned i)
{
    const HalBluetoothStatus *s=hal_bluetooth_status();
    return i>=2 && i<bt_count() && s->state==HAL_BLUETOOTH_CONNECTED && same(row(i),&s->connected);
}

const char *bt_row(unsigned i)
{
    if (!i) return i18n_text(prefs.bt_on ? UI_BT_ON : UI_BT_OFF);
    if (i==1) return i18n_text(searching || previous==HAL_BLUETOOTH_SCANNING ? UI_BT_STOP : UI_BT_SCAN);
    return row(i)->name;
}

const char *bt_hint(unsigned i)
{
    StringId id=UI_NAV;
    if (previous==HAL_BLUETOOTH_NO_REPLY) id=UI_BT_SILENT;
    else if (connecting || confirming || previous==HAL_BLUETOOTH_CONNECTING) id=UI_BT_LINKING;
    else if (failed) id=UI_BT_FAILED;
    else if (bt_linked(i)) id=UI_BT_DROP;
    else if (i>=2 && i<2u+prefs.bt_count) id=UI_BT_SAVED;
    else if (i>=2) id=UI_BT_LINK;
    else if (searching || previous==HAL_BLUETOOTH_SCANNING) id=UI_BT_SCANNING;
    else if (previous==HAL_BLUETOOTH_CONNECTED) id=UI_BT_CONNECTED;
    else if (previous==HAL_BLUETOOTH_STARTING) id=UI_BT_START;
    else if (scanned && !found) id=UI_BT_EMPTY;
    return i18n_text(id);
}

static void restart(void)
{
    stop();
    restarting=true;
    restart_at=hal_clock_milliseconds();
}

bool bt_forget(unsigned i)
{
    if (i<2 || i>=2u+prefs.bt_count) return false;
    const HalBluetoothStatus *s=hal_bluetooth_status();
    HalBluetoothDevice *slot=prefs.paired+(i-2);
    HalBluetoothDevice removed=*slot;
    bool pending=connecting || confirming || s->state==HAL_BLUETOOTH_CONNECTING;
    bool disconnect=bt_linked(i) || (pending && same(slot,&target));
    unsigned bytes=(prefs.bt_count-(i-2)-1)*sizeof *slot;
    memmove(slot,slot+1,bytes);
    memset(&prefs.paired[--prefs.bt_count],0,sizeof *slot);
    hal_audio_service();
    bool ok=state_save();
    hal_audio_service();
    if (!ok) {
        memmove(slot+1,slot,bytes);
        *slot=removed;
        ++prefs.bt_count;
        return false;
    }
    if (disconnect) restart();
    failed=false;
    refresh=true;
    return true;
}

void bt_select(unsigned i)
{
    if (i>=bt_count()) return;
    refresh=true;
    failed=false;
    if (!i) {
        prefs.bt_on=!prefs.bt_on;
        if (prefs.bt_on) bt_start(); else stop();
        settings_changed();
        return;
    }
    if (i==1 && (searching || previous==HAL_BLUETOOTH_SCANNING)) {
        searching=false;
        hal_bluetooth_stop_scan();
        return;
    }
    if (i>=2) target=*row(i);
    bool disconnect=bt_linked(i);
    // Echo Mini needs a fresh module before scanning again after a link.
    // Restart asynchronously, never wait inside the audio service loop.
    if (previous==HAL_BLUETOOTH_CONNECTED || previous==HAL_BLUETOOTH_CONNECTING ||
        previous==HAL_BLUETOOTH_NO_REPLY || confirming || (i==1 && !fresh)) {
        restart();
    }
    if (disconnect) return;
    connecting=i>=2;
    searching=i==1;
    if (searching) found=0;
}

bool bt_step(uint32_t now)
{
    if (prefs.bt_on && !suspended) {
        if (restarting && (int32_t)(now-restart_at)>=500) {
            restarting=false;
            hal_bluetooth_set_power(true);
            fresh=true;
        }
        hal_bluetooth_service();
        const HalBluetoothStatus *s=hal_bluetooth_status();
        if (s->state!=previous) {
            if (previous==HAL_BLUETOOTH_CONNECTED && routed) {
                hal_audio_pause();
                holding=routed=false;
            }
            confirming=s->state==HAL_BLUETOOTH_READY && s->pairing==HAL_BLUETOOTH_PAIRED;
            if (confirming) confirm_at=now;
            failed=previous==HAL_BLUETOOTH_CONNECTING && s->pairing==HAL_BLUETOOTH_PAIRING_FAILED;
            if (s->state==HAL_BLUETOOTH_CONNECTED) {
                remember(&s->connected);
                fresh=searching=connecting=scanned=false;
                found=0;
            }
            if (s->state==HAL_BLUETOOTH_NO_REPLY) searching=connecting=false;
            previous=s->state;
            refresh=true;
        }
        if (searching && s->state==HAL_BLUETOOTH_READY) {
            hal_bluetooth_scan();
            fresh=false;
            searching=false;
            scanned=true;
        }
        if (scanned && (s->state==HAL_BLUETOOTH_SCANNING || s->state==HAL_BLUETOOTH_READY)) {
            for (unsigned i=0;i<s->device_count && found<HAL_BLUETOOTH_DEVICE_CAPACITY;++i) {
                const HalBluetoothDevice *d=s->devices+i;
                if (!(s->found_now & (1u<<i)) || !*d->name ||
                    find(prefs.paired,prefs.bt_count,d)<prefs.bt_count ||
                    find(nearby,found,d)<found) continue;
                nearby[found++]=*d;
                refresh=true;
            }
        }
        if (connecting && (s->state==HAL_BLUETOOTH_READY || s->state==HAL_BLUETOOTH_SCANNING)) {
            hal_bluetooth_connect(&target);
            fresh=connecting=false;
        }
        if (confirming && now-confirm_at>=10000) {
            hal_bluetooth_disconnect();
            confirming=false;
            failed=refresh=true;
        }
    }
    bool changed=refresh;
    refresh=false;
    return changed;
}

void bt_cancel_hold(void) { holding=false; }

void bt_route(HalAudioStatus *sound,HalAudioJack jack,uint32_t now)
{
    // The transmitter needs time to open its analogue input. Hold DMA,
    // without advancing the song clock or blocking keys, while it settles.
    bool wireless=previous==HAL_BLUETOOTH_CONNECTED && jack==HAL_AUDIO_JACK_NONE;
    if (holding) {
        if (wireless && sound->token==hold_token && sound->state==HAL_AUDIO_PAUSED) {
            sound->state=HAL_AUDIO_PLAYING;
            if (now-hold_at<600) return;
            hal_audio_resume();
        }
        holding=false;
    }
    bool stream=wireless && sound->state==HAL_AUDIO_PLAYING;
    if (stream==routed) return;
    hal_bluetooth_set_stream(stream);
    routed=stream;
    if (stream) {
        hal_audio_pause();
        holding=true;
        hold_at=now;
        hold_token=sound->token;
    }
}
