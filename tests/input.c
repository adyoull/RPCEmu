/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdint.h>
#include <assert.h>
#include <string.h>
#include "input.h"

static uint8_t trace[1024];
static unsigned count,space;
static int mx,my,buttons;
unsigned keyboard_free_bytes(void){return space;}
static void emit(uint8_t code){
    assert(count<sizeof trace && space);
    trace[count++]=code;space--;
}
void keyboard_key_press(const uint8_t *p){emit(p[0]);if(p[1])emit(p[1]);}
void keyboard_key_release(const uint8_t *p){
    if(p[1])emit(p[0]);
    emit(0xf0);emit(p[1]?p[1]:p[0]);
}
void mouse_mouse_move_relative(int x,int y){mx+=x;my+=y;}
void mouse_mouse_press(int b){buttons|=b;}
void mouse_mouse_release(int b){buttons&=~b;}

static void edit_event(unsigned code,const unsigned char physical[128]){
     deliver_keys(code,physical,0);
     deliver_keys(0,physical,50000);
     deliver_keys(0,physical,100000);
 }
 int main(void){
    unsigned char state[128]={0};
    for(unsigned i=0;i<sizeof keys/sizeof *keys;i++){
        Key *key=&keys[i];
        assert(key->key<128 && !state[key->key]);
        assert(key->scan[0] && (key->scan[0]==0xe0)==!!key->scan[1]);
        state[key->key]=1;
    }
    memset(state,0,sizeof state);
    space=256;
    state[3]=state[65]=1;
    apply_keys(state);apply_keys(state);
    release_input();
    const uint8_t shifted[]={0x12,0x1c,0xf0,0x1c,0xf0,0x12};
    assert(count==sizeof shifted && !memcmp(trace,shifted,count));
    memset(state,0,sizeof state);
    state[57]=1;
    space=4;count=0;
    apply_keys(state);
    assert(count==0);
    space=5;apply_keys(state);
    assert(count==2 && reserved_breaks==3);
    space=2;release_input();
    assert(releasing && count==2 && reserved_breaks==3);
    space=3;release_input();
    const uint8_t up[]={0xe0,0x75,0xe0,0xf0,0x75};
    assert(!releasing && !reserved_breaks && count==5 && !memcmp(trace,up,count));
    for(space=0;space<=256;) {
        unsigned n=space;
        count=0;memset(state,1,sizeof state);
        apply_keys(state);release_input();
        assert(!releasing && !reserved_breaks && count<=n);
        space=n+1;
    }
    int masks[]={0,2,4,6,1,3,5,7};
    for(int i=0;i<8;i++){
        for(int j=0;j<8;j++) {
            pointer_sample(1,100,100,i);assert(buttons==masks[i]);
            pointer_sample(1,100,100,j);assert(buttons==masks[j]);
        }
    }
    pointer_sample(1,101,99,4);assert(mx==0 && my==0);
    pointer_sample(1,102,98,4);assert(mx==1 && my==1);
    pointer_sample(0,300,800,4);assert(!buttons);
    pointer_sample(1,222,666,0);assert(mx==1 && my==1);
    pointer_sample(1,220,672,7);assert(mx==0 && my==-2);
    release_input();assert(!buttons && !tracking);
    /* Editing keys, including a Wimp event delivered after key-up.
       Replaying a held key must not create another make/break pair. */
    memset(state,0,sizeof state);
    space=256;count=0;
    edit_event(8,state);edit_event(127,state);
    edit_event(0x18c,state);edit_event(0x18d,state);
    edit_event(0x18f,state);edit_event(0x18e,state);
    const uint8_t edits[]={0x66,0xf0,0x66,0xe0,0x71,0xe0,0xf0,0x71,
        0xe0,0x6b,0xe0,0xf0,0x6b,0xe0,0x74,0xe0,0xf0,0x74,
        0xe0,0x75,0xe0,0xf0,0x75,0xe0,0x72,0xe0,0xf0,0x72};
    assert(count==sizeof edits && !memcmp(trace,edits,count));
    count=0;
    state[25]=1;
    apply_keys(state);edit_event(0x18c,state);
    state[25]=0;
    edit_event(0x18c,state);
    assert(count==5 && !memcmp(trace,edits+8,5) && !reserved_breaks);
    count=0;
    state[63]=1;edit_event(0x19f,state);release_input();
    assert(count==5 && trace[1]==0x7d);
    for(int alt=5;alt<=8;alt+=3){
        memset(state,0,sizeof state);space=256;count=0;
        state[alt]=1;
        assert(!fullscreen_key(state));apply_keys(state);
        assert(reserved_breaks);
        for(int j=0;j<3;j++){
            state[alt]=state[67]=1;
            assert(fullscreen_key(state)==(j==0));
            assert(!state[67] && !state[alt]);
            if(j==0)release_input();
            apply_keys(state);
            assert(!reserved_breaks);
        }
        state[alt]=1;assert(!fullscreen_key(state) && !state[alt]);
        state[alt]=state[67]=1;assert(fullscreen_key(state));
        state[67]=1;assert(!fullscreen_key(state) && !state[67]);
        assert(!fullscreen_key(state));
        state[67]=1;assert(!fullscreen_key(state) && state[67]);
        state[alt]=state[4]=1;assert(!fullscreen_key(state) && state[67] && state[alt]);
    }
    puts("PASS Alt+F both Alt keys, repeat, release, plain F and Ctrl+Alt+F");
    puts("PASS editing keys, Wimp tap fallback, held keys and Page Up");
    puts("PASS key matrix, ordered Shift, extended release, 257 FIFO capacities, three buttons and motion");
    return 0;
}