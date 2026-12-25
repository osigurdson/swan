/* Throwaway: the proposed API over today's swan.h, to compare layouts. */
#include "swan.h"
#include <stdio.h>
#include <string.h>
typedef struct swan_ui sw_ui; typedef struct swan_app sw_app; typedef struct swan_rect sw_rect; typedef enum swan_color sw_color;
typedef struct { struct swan_style s[12]; int n; } sw_style;
static inline sw_style S1(struct swan_style s){ sw_style r={0}; r.s[0]=s; r.n=1; return r; }
static inline sw_style SJ(const sw_style*a,int n){ sw_style r={0}; for(int i=0;i<n;i++) for(int j=0;j<a[i].n;j++) r.s[r.n++]=a[i].s[j]; return r; }
#define SW_STYLE(...) SJ((sw_style[]){__VA_ARGS__},(int)(sizeof((sw_style[]){__VA_ARGS__})/sizeof(sw_style)))
#define JOIN(...) SJ((const sw_style[]){{.n=0},__VA_ARGS__}, (int)(sizeof((const sw_style[]){{.n=0},__VA_ARGS__})/sizeof(sw_style)))
#define F(name,macro) static inline sw_style f_##name(float n){ return S1(macro(n)); }
F(p,SWAN_P) F(px,SWAN_PX) F(py,SWAN_PY) F(gap,SWAN_GAP) F(w,SWAN_W) F(h,SWAN_H) F(grow,SWAN_GROW)
static inline sw_style f_size(float n){ return S1(SWAN__STYLE(SWAN__TEXT_SIZE,n,0)); }
static inline sw_style f_disabled(int c){ return S1(SWAN_DISABLED(c)); }
static inline sw_style f_bg(sw_color c){ return S1(SWAN_BG(c)); }
static inline sw_style f_color(sw_color c){ return S1(SWAN_TEXT(c)); }
#define V(m) {.s={m},.n=1}
typedef sw_style (*ff)(float);
static const struct { sw_style text_xs,text_xl,text_2xl,text_center,text_right; ff p,px,py,gap,w,h,grow,text_px; sw_style (*disabled)(int); sw_style (*bg)(sw_color),(*text)(sw_color);
 sw_style w_full,flex_1,primary,success,warning,accent,error,outline,ghost,sm,lg,bold,overflow_y_auto,autofocus;
 struct { sw_style between,center,end; } justify; struct { sw_style end,center; } items; struct { sw_style md,lg,full; } rounded; } sw_s = {
 .p=f_p,.px=f_px,.py=f_py,.gap=f_gap,.w=f_w,.h=f_h,.grow=f_grow,.text_px=f_size,.disabled=f_disabled,.bg=f_bg,.text=f_color,
#define K(k,v) V(((struct swan_style){k,v,0}))
 .w_full=K(SWAN__W_FULL,0),.flex_1=K(SWAN__FLEX_1,1),.text_xs=K(SWAN__TEXT_SIZE,12),.text_xl=K(SWAN__TEXT_SIZE,20),.text_2xl=K(SWAN__TEXT_SIZE,24),.text_center=K(SWAN__TEXT_ALIGN,2),.text_right=K(SWAN__TEXT_ALIGN,3),.primary=K(SWAN__BG,SWAN_PRIMARY),.success=K(SWAN__BG,SWAN_SUCCESS),.warning=K(SWAN__BG,SWAN_WARNING),.accent=K(SWAN__BG,SWAN_ACCENT),.error=K(SWAN__BG,SWAN_ERROR),
 .outline=K(SWAN__VARIANT,1),.ghost=K(SWAN__VARIANT,2),.sm=K(SWAN__SIZE,0),.lg=K(SWAN__SIZE,2),.bold=K(SWAN__BOLD,1),.overflow_y_auto=K(SWAN__OVERFLOW_Y_AUTO,1),.autofocus=K(SWAN__AUTOFOCUS,1),
 .justify={K(SWAN__JUSTIFY,3),K(SWAN__JUSTIFY,1),K(SWAN__JUSTIFY,2)},.items={K(SWAN__ITEMS,2),K(SWAN__ITEMS,1)},.rounded={K(SWAN__ROUNDED,6),K(SWAN__ROUNDED,8),K(SWAN__ROUNDED,9999)} };
static const struct { sw_color primary,primary_content,secondary,accent,success,warning,error,base_200,base_300,base_content,muted; } sw_c = {
 SWAN_PRIMARY,SWAN_PRIMARY_CONTENT,SWAN_SECONDARY,SWAN_ACCENT,SWAN_SUCCESS,SWAN_WARNING,SWAN_ERROR,SWAN_BASE_200,SWAN_BASE_300,SWAN_BASE_CONTENT,SWAN_MUTED };
#define ONCE SWAN__ONCE
#define sw_row(ui,...) for(int ONCE=({ sw_style j=JOIN(__VA_ARGS__); swan_row_begin_with(ui,j.s,j.n); 0;}); ONCE<1; ONCE=1, swan_row_end(ui))
#define sw_col(ui,...) for(int ONCE=({ sw_style j=JOIN(__VA_ARGS__); swan_col_begin_with(ui,j.s,j.n); 0;}); ONCE<1; ONCE=1, swan_col_end(ui))
#define sw_label(ui,t,...) ({ sw_style j=JOIN(__VA_ARGS__); swan_label_with(ui,t,j.s,j.n); })
#define sw_btn(ui,t,...) ({ sw_style j=JOIN(__VA_ARGS__); swan_button_with(ui,t,j.s,j.n); })
#define sw_input(ui,b,c,...) ({ sw_style j=JOIN(__VA_ARGS__); swan_input_with(ui,b,c,j.s,j.n); })
#define sw_key swan_key
#define sw_spacer swan_spacer
#define sw_space swan_space
#define sw_run swan_run
static inline void sw_fill(sw_ui *ui, sw_rect r, int rad, sw_color role){ swan_fill(ui,r,rad,swan_color(ui,role)); }
#define sw_text(ui,x,y,t,role) swan_text(ui,x,y,t,swan_color(ui,role))
#define sw_clip(ui,r,rad) for(int ONCE=(swan_clip_begin(ui,r,rad),0); ONCE<1; ONCE=1, swan_clip_end(ui))
#define sw_text_width swan_text_width
#define sw_text_height swan_text_height
#define sw_theme_at swan_theme_at
#define sw_theme_name swan_theme_name
#define sw_set_theme swan_set_theme
#define sw_input_submitted swan_input_submitted
static void cancel(void){} static void save_settings(void){}
