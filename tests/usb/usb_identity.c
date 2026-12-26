// Exercise the generated source units that are linked into the USB overlay.
#include "device/usb_audio.h"
#include "device/msc.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    const uint8_t expected[]={16,3,'F',0,'e',0,'r',0,'r',0,'i',0,'t',0,'e',0};
    for (int dac=0;dac<=1;dac++) {
        UsbDevice dev;
        UsbAudio audio;
        if (dac) usb_audio_init(&audio,&dev);
        else usb_device_init(&dev,"test",2);
        UsbSetup req={0x80,6,0x0100,0,18};
        UsbReply r=dac ? usb_audio_setup(&audio,req) : usb_device_setup(&dev,req);
        assert(r.kind==USB_REPLY_DATA && r.length==18 && r.data[14]==1 && r.data[15]==2);
        for (int i=1;i<=2;i++) {
            req=(UsbSetup){0x80,6,0x0300+i,0x0409,255};
            r=dac ? usb_audio_setup(&audio,req) : usb_device_setup(&dev,req);
            assert(r.kind==USB_REPLY_DATA && r.length==sizeof expected);
            assert(!memcmp(r.data,expected,sizeof expected));
        }
    }
    Msc disk;
    MscLun lun={.present=true,.sector_count=1024,.product="Internal"};
    msc_init(&disk,&lun,1);
    uint8_t cbw[31]={'U','S','B','C',[8]=36,[12]=0x80,[14]=6,[15]=0x12,[19]=36};
    uint8_t reply[64];
    uint32_t length;
    msc_receive(&disk,cbw,sizeof cbw);
    assert(msc_next_in(&disk,reply,sizeof reply,&length) && length==36);
    assert(!memcmp(reply+8,"Ferrite ",8));
    puts("USB storage + DAC manufacturer/product and SCSI vendor: Ferrite");
}
