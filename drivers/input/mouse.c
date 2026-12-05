#include "mouse.h"
/* Shared PS/2 and USB pointer. Coordinates are logical 640x400 pixels. */
static BarnixMouse ps2_mouse_state={320,200,0,0,0};
static unsigned char source_present[96];
static unsigned int source_buttons[96];
static int wheel_total,horizontal_total,motion_x,motion_y;
static unsigned char packet[4];
static unsigned int packet_index;
static unsigned char ps2_id;
static unsigned int ps2_packet_size=3;
static const char *ps2_status="not probed";
void mouse_reset(void) {ps2_mouse_state=(BarnixMouse){320,200,0,0,0};packet_index=0;ps2_id=0;ps2_packet_size=3;ps2_status="not probed";wheel_total=horizontal_total=motion_x=motion_y=0;for(int i=0;i<96;i++){source_present[i]=0;source_buttons[i]=0;}}
void mouse_get(BarnixMouse *out) {if(out)*out=ps2_mouse_state;}
const char *mouse_ps2_status(void) {return ps2_status;}
unsigned int mouse_ps2_id(void) {return ps2_id;}
void mouse_ps2_set_id(unsigned char id) {ps2_id=id;ps2_packet_size=(id==3||id==4)?4:3;packet_index=0;}
int mouse_feed(unsigned char byte) {
    if(!packet_index && !(byte&8))return 0;
    packet[packet_index++]=byte;if(packet_index<ps2_packet_size)return 0;packet_index=0;
    int dx=packet[1]-((packet[0]&16)?256:0),dy=packet[2]-((packet[0]&32)?256:0);
    if(packet[0]&0xc0)dx=dy=0;
    unsigned int buttons=packet[0]&7;int wheel=0;
    if(ps2_packet_size==4){wheel=packet[3]&15;if(wheel&8)wheel-=16;
        if(ps2_id==4){if(packet[3]&16)buttons|=BARNIX_MOUSE_BACK;if(packet[3]&32)buttons|=BARNIX_MOUSE_FORWARD;}}
    return mouse_source(0,1,dx,-dy,buttons,wheel,0);
}
/* HID boot protocol has no report ID; ignore optional trailing bytes. */
int mouse_usb_report(const unsigned char *report,unsigned int length) {
    if(!report || length<3)return 0;
    int dx=report[1]-(report[1]&128?256:0);
    int dy=report[2]-(report[2]&128?256:0);
    return mouse_relative(dx,dy,report[0]);
}
void mouse_motion(int *dx,int *dy) {
    if(dx)*dx=motion_x;
    if(dy)*dy=motion_y;
    motion_x=motion_y=0;
}
void mouse_pointer(BarnixPointer *out) {
    if(out){out->mouse=ps2_mouse_state;out->wheel=wheel_total;out->horizontal=horizontal_total;}
}
int mouse_source_ex(unsigned int source,int connected,int dx,int dy,unsigned int buttons,int wheel,int horizontal,int accel) {
    if(source>=96)return 0;
    source_present[source]=!!connected;source_buttons[source]=connected?(buttons&31):0;
    unsigned int all_buttons=0;int available=0;
    for(int i=0;i<96;i++){all_buttons|=source_buttons[i];available|=source_present[i];}
    /* Bound untrusted HID deltas before adding to the logical cursor. */
    if(dx>640)dx=640;
    if(dx< -640)dx= -640;
    if(dy>400)dy=400;
    if(dy< -400)dy= -400;
    /* Games need movement past the screen edge: keep unclamped deltas. */
    if(motion_x+dx>-(1<<24)&&motion_x+dx<(1<<24))motion_x+=dx;
    if(motion_y+dy>-(1<<24)&&motion_y+dy<(1<<24))motion_y+=dy;
    /* The visible pointer (not the raw motion games read) is accelerated: 2x for slow movement up to 5x for a quick flick,
     * because the logical 640x400 plane is stretched over the whole screen and a real mouse felt slow. The key-mouse keeps its own speed. */
    int pdx=dx,pdy=dy;
    if(accel&&source!=95){
        static int rest_x,rest_y;
        int ax=dx<0?-dx:dx,ay=dy<0?-dy:dy;
        int vx=dx*(16+(ax>24?24:ax))+rest_x,vy=dy*(16+(ay>24?24:ay))+rest_y;
        pdx=vx/8;rest_x=vx%8;pdy=vy/8;rest_y=vy%8;
    }
    int x=ps2_mouse_state.x+pdx,y=ps2_mouse_state.y+pdy;
    if(x<0)x=0;
    if(x>639)x=639;
    if(y<0)y=0;
    if(y>399)y=399;
    int changed=x!=ps2_mouse_state.x||y!=ps2_mouse_state.y||all_buttons!=ps2_mouse_state.buttons||available!=ps2_mouse_state.available||wheel||horizontal;
    wheel_total=(int)((unsigned int)wheel_total+(unsigned int)wheel);
    horizontal_total=(int)((unsigned int)horizontal_total+(unsigned int)horizontal);
    ps2_mouse_state.x=x;ps2_mouse_state.y=y;ps2_mouse_state.buttons=all_buttons;
    ps2_mouse_state.available=available;
    if(changed)ps2_mouse_state.sequence++;
    return changed;
}
/* Relative sources are accelerated; absolute ones (tablets) pass the exact delta to the reported point. */
int mouse_source(unsigned int source,int connected,int dx,int dy,unsigned int buttons,int wheel,int horizontal) {
    return mouse_source_ex(source,connected,dx,dy,buttons,wheel,horizontal,1);
}
int mouse_relative(int dx,int dy,unsigned int buttons) {
    return mouse_source(0,1,dx,dy,buttons&7,0,0);
}

static unsigned char mouse_in(unsigned short port) {unsigned char v;__asm__ volatile("inb %1,%0":"=a"(v):"Nd"(port));return v;}
static void mouse_out(unsigned short port,unsigned char v) {__asm__ volatile("outb %0,%1"::"a"(v),"Nd"(port));}
static int ready_write(void) {for(int i=0;i<100000;i++)if(!(mouse_in(0x64)&2))return 0;return -1;}
static int controller(unsigned char command) {if(ready_write())return -1;mouse_out(0x64,command);return 0;}
static int send_data(unsigned char data) {if(ready_write())return -1;mouse_out(0x60,data);return 0;}
static int response(int aux) {
    for(int i=0;i<200000;i++) {
        unsigned char status=mouse_in(0x64);
        if(status&1){int byte=mouse_in(0x60);if(!aux||(status&32))return byte;}
    }
    return -1;
}
static int mouse_command(unsigned char command) {
    for(int i=0;i<3;i++) {
        if(controller(0xd4)||send_data(command))return -1;
        int reply=response(1);if(reply==0xfa)return 0;if(reply!=0xfe)return -1;
    }
    return -1;
}
static int mouse_sample_rate(unsigned char rate) {
    return mouse_command(0xf3)||mouse_command(rate)?-1:0;
}
static int mouse_device_id(void) {
    if(controller(0xd4)||send_data(0xf2))return -1;
    if(response(1)!=0xfa)return -1;
    return response(1);
}
void mouse_init(void) {
    mouse_reset();
    if(controller(0xad)) {ps2_status="i8042 controller did not respond";return;} /* keyboard temporarily disabled during ACK exchange */
    for(int i=0;i<96&&(mouse_in(0x64)&1);i++)mouse_in(0x60);
    if(controller(0xa8)||controller(0x20)) {ps2_status="auxiliary port unavailable";goto done;}
    int config=response(0);if(config<0) {ps2_status="i8042 configuration timed out";goto done;}
    /* IRQ handlers are not installed: both ports use the shared polling path. */
    if(controller(0x60)||send_data(config&~0x23)) {ps2_status="i8042 configuration failed";goto done;}
    if(mouse_command(0xf6)) {ps2_status="no PS/2 mouse ACK";goto done;}
    if(!mouse_sample_rate(200)&&!mouse_sample_rate(100)&&!mouse_sample_rate(80)){
        int id=mouse_device_id();
        if(id==3||id==4)mouse_ps2_set_id((unsigned char)id);
        else if(!mouse_sample_rate(200)&&!mouse_sample_rate(200)&&!mouse_sample_rate(80)){
            id=mouse_device_id();if(id==4)mouse_ps2_set_id(4);
        }
    }
    if(mouse_command(0xf4)) {ps2_status="PS/2 reporting could not start";goto done;}
    mouse_source(0,1,0,0,0,0,0);
    ps2_status="ready";
done:
    controller(0xae);
}
