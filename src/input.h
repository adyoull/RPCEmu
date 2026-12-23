/* SPDX-License-Identifier: GPL-2.0-or-later
 * PRM internal key number -> IBM PS/2 set 2. Ignore Master aliases.
 * Poll while the guest owns the caret. Wimp key codes lack key-up. */
#include "keyboard.h"
#include <string.h>
typedef struct {unsigned char key, scan[2], down;} Key;
#define K(n,c) {n,{c,0},0}
#define E(n,c) {n,{0xe0,c},0}
static Key keys[]={
 K(112,0x76),K(113,5),K(114,6),K(115,4),K(20,0x0c),K(116,3),K(117,0x0b),
 K(22,0x83),K(118,0x0a),K(119,1),K(30,9),K(28,0x78),K(29,7),K(31,0x7e),
 K(45,0x0e),K(48,0x16),K(49,0x1e),K(17,0x26),K(18,0x25),K(19,0x2e),
 K(52,0x36),K(36,0x3d),K(21,0x3e),K(38,0x46),K(39,0x45),K(23,0x4e),
 K(93,0x55),K(47,0x66),K(96,0x0d),K(16,0x15),K(33,0x1d),K(34,0x24),
 K(51,0x2d),K(35,0x2c),K(68,0x35),K(53,0x3c),K(37,0x43),K(54,0x44),
 K(55,0x4d),K(56,0x54),K(88,0x5b),K(120,0x5d),K(4,0x14),K(65,0x1c),
 K(81,0x1b),K(50,0x23),K(67,0x2b),K(83,0x34),K(84,0x33),K(69,0x3b),
 K(70,0x42),K(86,0x4b),K(72,0x4c),K(79,0x52),K(73,0x5a),K(3,0x12),
 K(94,0x61),K(97,0x1a),K(66,0x22),K(82,0x21),K(99,0x2a),K(100,0x32),
 K(85,0x31),K(101,0x3a),K(102,0x41),K(103,0x49),K(104,0x4a),K(6,0x59),
 K(64,0x58),K(5,0x11),K(98,0x29),E(8,0x11),E(7,0x14),
 E(61,0x70),E(62,0x6c),E(63,0x7d),E(89,0x71),E(105,0x69),E(78,0x7a),
 E(57,0x75),E(25,0x6b),E(41,0x72),E(121,0x74),K(77,0x77),E(74,0x4a),
 K(91,0x7c),K(90,0x7b),K(27,0x6c),K(42,0x75),K(43,0x7d),K(59,0x79),
 K(122,0x6b),K(123,0x73),K(26,0x74),K(107,0x69),K(124,0x72),K(108,0x7a),
 E(60,0x5a),K(106,0x70),K(76,0x71)
};
#undef K
#undef E
static int old_buttons, last_x,last_y,tracking;
#ifdef INPUT_WIMP
static unsigned key_scans, key_probes;
static int key_down(int n) {
    int pressed=0;
    key_probes++;
    return !_swix(OS_Byte,_INR(0,1)|_OUT(1),121,n^0x80,&pressed) && (pressed&255)==255;
}
#endif
static void mouse_state(int b) {
    int now=((b&4)>>2)|((b&2)<<1)|((b&1)<<1);
    if(now!=old_buttons){
        mouse_mouse_move_relative(0,0);
        if(now&~old_buttons) mouse_mouse_press(now&~old_buttons);
        if(old_buttons&~now) mouse_mouse_release(old_buttons&~now);
        old_buttons=now;
    }
}
/* Keep make and break codes atomic. Reserve room for the eventual
   release before accepting a new press. Guest replies also occupy the
   FIFO, so a delayed break must be retried even after the caret leaves. */
static unsigned reserved_breaks;
static int releasing;
static void apply_keys(const unsigned char state[128]) {
    for(int phase=0;phase<4;phase++) {
        for(unsigned i=0;i<sizeof keys/sizeof *keys;i++) {
            Key *k=&keys[i];
            int mod=k->key>=3 && k->key<=8;
            int v=state && state[k->key];
            if(v==k->down || phase!=(v?3-mod:mod))continue;
            unsigned make=k->scan[1]?2:1;
            if(v) {
                if(keyboard_free_bytes()<reserved_breaks+2*make+1)return;
                keyboard_key_press(k->scan);
                reserved_breaks+=make+1;
            } else {
                if(keyboard_free_bytes()<make+1)return;
                keyboard_key_release(k->scan);
                reserved_breaks-=make+1;
            }
            k->down=v;
        }
    }
}
/* RISC OS Wimp Key_Pressed codes for editing/navigation. The physical
 * matrix remains the authority for holds, modifiers and ordinary typing.
 * A quick tap may already be up when we get the event. */
static unsigned edit_key(unsigned code) {
    if(code==8)return 47;   /* Backspace */
    if(code==127)return 89; /* Delete */
    if(code==30)return 62;  /* Home */
    if(code<0x180 || code>0x1ff)return 0;
    switch(code&~0x30u) {
        case 0x18b:return 105; /* Copy/End */
        case 0x18c:return 25;
        case 0x18d:return 121;
        case 0x18e:return 41;
        case 0x18f:return 57;
        case 0x1cd:return 61;
        default:return 0;
    }
}
static unsigned tap_key,tap_mod;
static uint64_t tap_until;
static void deliver_keys(unsigned code,const unsigned char physical[128],uint64_t slots) {
    unsigned k=edit_key(code);
    if(tap_key && (slots>=tap_until || k)){
        tap_key=0;
        apply_keys(physical);
    }
    if(k){
        /* Prefer Page Up/Down to the shifted-arrow Wimp alias. A key
         * already delivered by the matrix scan needs no second make. */
        unsigned page=k==57?63:k==41?78:0;
        int down=0;
        for(unsigned i=0;i<sizeof keys/sizeof *keys;i++)
            if(keys[i].key==k || keys[i].key==page)down|=keys[i].down;
        if(!down && !(page && physical[page])){
            tap_key=k;
            tap_mod=code>=0x180?code&0x30:0;
            /* Do not send make and break back-to-back. Give the guest
             * time to service the keyboard even on a slow host. */
            tap_until=slots+100000;
        }
    }
    if(!tap_key){apply_keys(physical);return;}
    unsigned char state[128];
    memcpy(state,physical,sizeof state);
    if((tap_mod&16) && !state[6])state[3]=1;
    if((tap_mod&32) && !state[7])state[4]=1;
    state[tap_key]=1;
    apply_keys(state);
}
static void release_input(void) {
    tap_key=0;
    apply_keys(NULL);
    releasing=reserved_breaks!=0;
    mouse_state(0); tracking=0;
}
static void pointer_sample(int inside,int x,int y,int buttons) {
    if(!inside){tracking=0;mouse_state(0);return;}
    if(tracking) {
        int dx=(x-last_x)/2,dy=(last_y-y)/2;
        if(dx || dy)mouse_mouse_move_relative(dx,dy);
        /* Keep fractional motion on high-resolution host desktops. */
        last_x+=2*dx; last_y-=2*dy;
    } else {
        last_x=x;last_y=y;tracking=1;
    }
    mouse_state(buttons&7);
}
/* Consume Alt+F until the keys are released, even across a caret change.
 * Holding Alt and tapping F again is a new press. */
static inline int fullscreen_key(unsigned char state[128]){
    static int consumed;
    int alt=state[5] || state[8], f=state[67];
    int fire=alt && f && !(consumed&1) && !state[4] && !state[7] && !state[3] && !state[6];
    if(fire)consumed=3;
    if(!f)consumed&=~1;
    if(!alt)consumed&=~2;
    if(consumed&1)state[67]=0;
    if(consumed&2)state[5]=state[8]=0;
    return fire;
}
#ifdef INPUT_WIMP
static int sample_keyboard(unsigned event_key) {
     unsigned char state[128]={0};
     /* OS_Byte 121 range mode. Internal keys 0..2 are aliases.
      * A positive result is not guaranteed to be the lowest pressed
      * key. Retain the exact matrix scan for chords and on SWI errors.
      * An empty matrix still has to send breaks and handle Wimp taps. */
     int any=0;
     key_scans++;
     if(_swix(OS_Byte,_INR(0,1)|_OUT(1),121,3,&any) || (any&255)!=255){
         for(unsigned i=0;i<sizeof keys/sizeof *keys;i++)
             state[keys[i].key]=key_down(keys[i].key);
     }
     if(fullscreen_key(state))return 1;
     deliver_keys(event_key,state,executed);
     return 0;
 }
 #endif
