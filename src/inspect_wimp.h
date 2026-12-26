/* SPDX-License-Identifier: GPL-2.0-or-later
 * Included by the Wimp front end. No access to the guest during Wimp_PollIdle.
 * All reads occur after engine_poll has parked the worker, or on core 0. */
#include "arm.h"
#include "inspector.h"

enum { INS_WIDTH=928, INS_HEIGHT=784, INS_ACTION=11 };
static struct {
    InspectorData data;
    int window,open,frozen,registers,flip,freeze,caption;
    int labels[INS_ROWS],values[INS_ROWS];
    char names[INS_ROWS][20],text[INS_ROWS][INS_CHARS];
    char flip_name[16],freeze_name[16],status[28];
} inspector;

static void inspect_capture(unsigned stamp){
    InspectorSample v;
    memset(&v,0,sizeof v);
    v.count=(InspectorCounts){executed,stamp,native_slots,frames,hostfs_read,
        hostfs_written,hostfs_calls,hostfs_epoch};
    v.name=profile.name;
    v.processor=options[1].items[machine.model];
    v.speed=options[5].items[turbo];
    memcpy(v.reg,arm.reg,sizeof v.reg);
    v.pc=PC;v.legacy=cpsr==15;v.status=arm.reg[cpsr];v.mode=arm.mode;
    v.paused=paused;v.translated=turbo==3;
    v.requested=multicore;v.worker=engine_active();v.cpu_core=worker_core;
#ifdef RPCEMU_NEON_SWITCH
    if(v.worker)v.mwc_build=mwc_build;
#endif
    v.compiled=native_compiles;v.width=width;v.height=height;
    v.neon=vidc_using_neon();v.plot_errors=plot_errors;
    if(hostfs_enabled){
        v.host=share_writable?2:1;
        if(shared_online)v.shared=shared_writable?2:1;
    }
    v.fs_op=hostfs_last_op;v.reason=hostfs_last_reason;
    v.fs_errors=hostfs_errors;v.last_error=hostfs_last_error;
    v.disc=*machine_disc?(image_readonly?1:2):0;
    v.sectors_in=image_reads;v.sectors_out=image_writes;
    v.network=config.network_type==NetworkType_NAT;v.network_ready=net_registered;
    v.tx=net_tx;v.rx=net_rx;v.drops=net_drops;v.net_errors=net_errors;
    inspect_format(&inspector.data,&v);
}

/* Each Wimp icon keeps its own indirect buffer for the window's lifetime.
 * Request redraw only for fields whose displayed value has changed. */
static void inspect_change(int id,char *buf,size_t size,const char *value){
    if(!strcmp(buf,value))return;
    snprintf(buf,size,"%s",value);
    if(inspector.open){
        int state[4]={inspector.window,id,0,0};
        _swix(Wimp_SetIconState,_IN(1),state);
    }
}
static void inspect_render(void){
    int page=inspector.registers;
    for(int i=0;i<INS_ROWS;i++){
        inspect_change(inspector.labels[i],inspector.names[i],sizeof inspector.names[i],
                       inspector_labels[page][i]);
        inspect_change(inspector.values[i],inspector.text[i],sizeof inspector.text[i],
                       inspector.data.page[page][i]);
    }
    inspect_change(inspector.flip,inspector.flip_name,sizeof inspector.flip_name,
                   page?"Overview":"Registers");
    inspect_change(inspector.freeze,inspector.freeze_name,sizeof inspector.freeze_name,
                   inspector.frozen?"Unfreeze":"Freeze");
    inspect_change(inspector.caption,inspector.status,sizeof inspector.status,
                   inspector.frozen?"Frozen snapshot":"Live every 0.5 seconds");
}
static void inspect_tick(unsigned stamp){
    if(!inspector.open || inspector.frozen || !live)return;
    InspectorData *d=&inspector.data;
    if(d->valid && d->paused==paused && stamp-d->previous.time<INS_INTERVAL)return;
    inspect_capture(stamp);
    inspect_render();
}
static void inspect_close(void){
    inspector.open=0;
    close_win(inspector.window);
}
static void inspect_toggle(void){
    static char title[]="RPCEmu machine inspector";
    if(inspector.open){inspect_close();return;}
    if(!live)return;
    if(!inspector.window){
        int win=inspector.window=new_window(title,sizeof title,INS_WIDTH,INS_HEIGHT,1);
        for(int i=0;i<INS_ROWS;i++){
            int b=-68-i*60-(i>=4?14:0)-(i>=8?14:0);
            inspector.labels[i]=control(win,12,b,216,b+52,0x17000211,
                inspector.names[i],sizeof inspector.names[i],NULL);
            inspector.values[i]=control(win,232,b,908,b+52,0x1700003d,
                inspector.text[i],sizeof inspector.text[i],"R2");
        }
        inspector.caption=control(win,24,-764,452,-712,0x17000011,
            inspector.status,sizeof inspector.status,NULL);
        inspector.flip=control(win,472,-764,684,-712,0x1700303d,
            inspector.flip_name,sizeof inspector.flip_name,"R5,3");
        inspector.freeze=control(win,700,-764,908,-712,0x1700303d,
            inspector.freeze_name,sizeof inspector.freeze_name,"R5,3");
    }
    inspector.data.valid=inspector.frozen=inspector.registers=0;
    inspect_capture(now());
    inspect_render();
    show(inspector.window,INS_WIDTH,INS_HEIGHT);
    inspector.open=1;
}
static void inspect_click(int icon){
    if(icon==inspector.flip)inspector.registers=!inspector.registers;
    else if(icon==inspector.freeze){
        inspector.frozen=!inspector.frozen;
        if(!inspector.frozen){
            inspector.data.valid=0;
            inspect_capture(now());
        }
    }else return;
    inspect_render();
}
