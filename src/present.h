/* SPDX-License-Identifier: GPL-2.0-or-later
 * Presentation geometry in OS units. Source y increases down from top.
 * Wimp work coordinates increase up, and the top-left is (0,0). */
#ifndef PRESENT_H
#define PRESENT_H
#include <stdint.h>
#include <string.h>
typedef struct { int x,y,width,height; } View;
typedef struct { int x0,y0,x1,y1; } Rect;
/* ScreenExt 0.5.7 publishes the primary width in OS units. Only use
 * a confirmed equal-width pair. Never infer a split from aspect ratio. */
enum { SCREEN_SECONDARY, SCREEN_PRIMARY, SCREEN_DESKTOP };
static inline View screen_view(int sw,int sh,int primary,int left,int target){
    View v={0,0,sw,sh};
    if(target==SCREEN_DESKTOP || primary<128 || primary>=sw ||
       sw-primary!=primary || (left!=0 && left!=1))return v;
    v.width=primary;
    if((target==SCREEN_PRIMARY)==left)v.x=primary;
    return v;
}
static inline int fit_view(int x,int y,int w,int h,int dw,int dh,View *v) {
    if(w<1 || h<1 || w>32768 || h>32768 ||
       dw<1 || dh<1 || dw>8192 || dh>8192)return 0;
    int a=w,b=h;
    if(w*dh>h*dw)a=h*dw/dh;
    else b=w*dh/dw;
    if(!a || !b)return 0;
    v->x=x+(w-a)/2;v->y=y+(h-b)/2;
    v->width=a;v->height=b;
    return 1;
}
/* Round outward and allow two host pixels for sprite scale rounding. */
static inline int damage(View v,int rows,int lo,int hi,int xstep,int ystep,Rect *r) {
    if(rows<1 || rows>1536 || lo<0 || lo>=hi || hi>rows ||
       v.width<=0 || v.height<=0 || v.height>32768 ||
       xstep<1 || ystep<1 || xstep>32 || ystep>32)return 0;
    r->x0=v.x-2*xstep;
    r->x1=v.x+v.width+2*xstep;
    r->y0=v.y+v.height-(hi*v.height+rows-1)/rows-2*ystep;
    r->y1=v.y+v.height-lo*v.height/rows+2*ystep;
    return 1;
}
/* Rectangle in source pixels, half-open. Keep an exact copy of the
 * last presented pixels, including both old and new cursor positions. */
static inline int changed_pixels(uint32_t *seen,const uint32_t *pixels,int w,
                                 int lo,int hi,Rect *box){
    *box=(Rect){w,hi,0,lo};
    for(int y=lo;y<hi;y++){
        uint32_t *a=seen+w*y;
        const uint32_t *b=pixels+w*y;
        if(!memcmp(a,b,w*sizeof *a))continue;
        int l=0,r=w;
        while(l<box->x0 && a[l]==b[l])l++;
        while(r>box->x1 && a[r-1]==b[r-1])r--;
        if(l<box->x0)box->x0=l;
        if(r>box->x1)box->x1=r;
        if(y<box->y0)box->y0=y;
        box->y1=y+1;
        memcpy(a+l,b+l,(r-l)*sizeof *a);
    }
    return box->x1>box->x0;
}
static inline int pixel_damage(View v,int w,int h,Rect box,int xs,int ys,Rect *out){
    if(w<1 || w>2048 || v.width>32768 || box.x0<0 || box.x1>w ||
       box.x0>=box.x1 || !damage(v,h,box.y0,box.y1,xs,ys,out))return 0;
    out->x0=v.x+box.x0*v.width/w-2*xs;
    out->x1=v.x+(box.x1*v.width+w-1)/w+2*xs;
    return 1;
}
/* Windowed coordinates are always native host pixels. Extents use
 * RISC OS units. Only the visible part is limited by the desktop. */
static inline int bounded(int n,int lo,int hi) {
    return n<lo?lo:n>hi?hi:n;
}
static inline int desktop_view(int sw,int sh,int xs,int ys,int w,int h,
                                int anchor,int left,int top,View *v) {
    if(sw<128 || sh<160 || xs<1 || xs>32 || ys<1 || ys>32 ||
       w<1 || h<1 || w>2048 || h>1536)return 0;
    int mw=(sw-64)/xs*xs,mh=(sh-112)/ys*ys;
    v->width=w*xs<mw?w*xs:mw;
    v->height=h*ys<mh?h*ys:mh;
    if(!anchor){left=(sw-v->width)/2;top=(sh+v->height)/2;}
    v->x=bounded(left,0,sw-48-v->width)/xs*xs;
    v->y=bounded(top-v->height,48,sh-48-v->height)/ys*ys;
    return 1;
}
static inline int grab_rect(int sw,int sh,const int *state,Rect *box) {
    box->x0=bounded(state[1],0,sw)+2;
    box->y0=bounded(state[2],0,sh)+2;
    box->x1=bounded(state[3],0,sw)-3;
    box->y1=bounded(state[4],0,sh)-3;
    return box->x1-box->x0>=32 && box->y1-box->y0>=32 &&
           box->x1<=32767 && box->y1<=32767;
}
static inline int near_edge(Rect box,int x,int y) {
    int dx=(box.x1-box.x0)/8,dy=(box.y1-box.y0)/8;
    return x<=box.x0+dx || x>=box.x1-dx || y<=box.y0+dy || y>=box.y1-dy;
}
#endif
