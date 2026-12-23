/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include "present.h"
#include "performance.h"

int main(void) {
    assert(host_budget(BALANCED,7,0,0)==2);
    assert(host_budget(MAXIMUM,0,0,1)==5);
    assert(host_budget(ADAPTIVE,9,0,0)==4);
    for(int mode=0;mode<=3;mode++){
        assert(host_budget(mode,999,1,1)==1);
        assert(!defer_present(mode,1,10,1,0));
        assert(!defer_present(mode,1,1,3,1));
        assert(!defer_present(mode,3,1,3,0));
    }
    assert(!defer_present(0,1,1,5,0) && defer_present(1,1,1,5,0));
    assert(defer_present(3,2,1,0,0) && !defer_present(2,2,1,0,0));
    puts("PASS scheduling budgets, input priority and bounded frame skipping");
    View v;
    Rect r;
    uint32_t old[32*20]={0},cur[32*20]={0};
    Rect box;
    cur[3*32+9]=1;cur[7*32+8]=2;
    assert(changed_pixels(old,cur,32,2,9,&box));
    assert(box.x0==8 && box.y0==3 && box.x1==10 && box.y1==8);
    assert(!changed_pixels(old,cur,32,0,20,&box));
    for(int i=0;i<640;i++){
        cur[i]^=3;
        assert(changed_pixels(old,cur,32,0,20,&box));
        assert(box.x0==i%32 && box.x1==i%32+1 && box.y0==i/32 && box.y1==i/32+1);
        assert(pixel_damage((View){-15,7,333,101},32,20,box,2,2,&r));
        assert(r.x0<=-15+i%32*333/32 && r.x1>=-15+(i%32+1)*333/32);
        assert(!memcmp(old,cur,sizeof old));
    }
    puts("PASS pixel changes, unchanged frames, edges and scaled rectangles");
    int modes[][2]={{2048,1152},{1920,1200},{1920,1080},{1440,900},
                    {1280,1024},{1280,720},{1024,768}};
    for(unsigned i=0;i<sizeof modes/sizeof *modes;i++){
        for(int step=1;step<=4;step*=2)for(int left=0;left<2;left++){
            int w=modes[i][0]*step,h=modes[i][1]*step;
            View a=screen_view(2*w,h,w,left,SCREEN_PRIMARY);
            View b=screen_view(2*w,h,w,left,SCREEN_SECONDARY);
            assert(a.width==w && b.width==w && a.height==h && b.height==h);
            assert(a.x==left*w && b.x==(1-left)*w && !a.y && !b.y);
            assert(fit_view(b.x,0,b.width,h,640,480,&v));
            assert(v.x>=b.x && v.x+v.width<=b.x+w && v.y>=0 && v.y+v.height<=h);
            int state[]={0,b.x,0,b.x+w,h};
            assert(grab_rect(2*w,h,state,&r) && r.x0>b.x && r.x1<b.x+w);
            assert(screen_view(2*w,h,w,left,SCREEN_DESKTOP).width==2*w);
            assert(screen_view(2*w,h,0,left,SCREEN_SECONDARY).width==2*w);
            assert(screen_view(w,h,w,left,SCREEN_SECONDARY).width==w);
            assert(screen_view(2*w,h,w,-1,SCREEN_SECONDARY).width==2*w);
        }
    }
    puts("PASS ScreenExt seven modes, either side, fit, capture and invalid layout fallback");
    assert(!fit_view(0,0,0,100,640,480,&v));
    assert(!fit_view(0,0,100,100,-1,480,&v));
    assert(fit_view(0,-2160,3840,2160,640,480,&v));
    assert(v.width==2880 && v.height==2160 && v.x==480 && v.y==-2160);
    assert(!damage(v,480,-1,1,2,2,&r));
    assert(!damage(v,480,0,481,2,2,&r));
    for(int xs=1;xs<=4;xs*=2)for(int ys=1;ys<=4;ys*=2){
         assert(desktop_view(1920*xs,1080*ys,xs,ys,640,480,0,0,0,&v));
         assert(v.width==640*xs && v.height==480*ys);
         assert(desktop_view(1920*xs,1080*ys,xs,ys,1280,720,1,1800*xs,900*ys,&v));
         assert(v.width==1280*xs && v.height==720*ys && v.x+v.width<=1920*xs);
         assert(desktop_view(800*xs,600*ys,xs,ys,1920,1080,1,-440,-50,&v));
         assert(v.x>=0 && v.y>=0 && v.width<800*xs && v.height<600*ys);
         int area[]={0,v.x,v.y,v.x+v.width,v.y+v.height};
         assert(grab_rect(800*xs,600*ys,area,&r));
         assert(near_edge(r,r.x1,r.y0));
         assert(!near_edge(r,(r.x0+r.x1)/2,(r.y0+r.y1)/2));
         area[3]=-5;
         assert(!grab_rect(800*xs,600*ys,area,&r));
     }
     puts("PASS native dimensions, desktop clipping and pointer bounds");
     unsigned n=0;
    for(int h=256;h<=1536;h+=16)
        for(int wh=130;wh<4200;wh+=173) {
            assert(fit_view(17,-wh+9,1920,wh,640,h,&v));
            for(int y=0;y<h;y++) {
                assert(damage(v,h,y,y+1,2,2,&r));
                double top=(double)(v.y+v.height)-((double)y*v.height)/h;
                double bot=top-(double)v.height/h;
                assert(r.y0<=bot && r.y1>=top);
                assert(r.x0<=v.x && r.x1>=v.x+v.width);
                n++;
            }
        }
    printf("PASS %u scaled row bounds\n",n);
}
