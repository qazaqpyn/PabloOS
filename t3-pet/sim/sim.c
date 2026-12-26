#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lvgl.h"
#include "app.h"

static uint16_t fb[360*360];
static uint16_t buf[360*360] __attribute__((aligned(16)));   /* LVGL asserts, and hangs, otherwise */
static uint32_t now;
static int px, py; static bool down;
static uint32_t tick(void){ return now; }
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *p){
    uint16_t *s=(uint16_t*)p;
    for(int y=a->y1;y<=a->y2;y++) for(int x=a->x1;x<=a->x2;x++) fb[y*360+x]=*s++;
    lv_display_flush_ready(d);
}
static void read_cb(lv_indev_t *i, lv_indev_data_t *d){ d->point.x=px; d->point.y=py; d->state=down?LV_INDEV_STATE_PRESSED:LV_INDEV_STATE_RELEASED; }
static void run(int ms){ for(int i=0;i<ms;i+=10){ now+=10; lv_timer_handler(); } }
static void tap(int x,int y){ px=x;py=y;down=true; run(90); down=false; run(150); }
static void shot(const char *name){ lv_obj_invalidate(lv_screen_active()); lv_refr_now(NULL); char f[64]; snprintf(f,sizeof f,"%s.raw",name); FILE *o=fopen(f,"wb"); fwrite(fb,2,360*360,o); fclose(o); }

/* stubs that record what the screen asked for */
void net_send_text(const char *t){ printf("send_text: '%s'\n",t); }
void net_send_voice(int16_t *s,size_t n){ (void)n; free(s); }
void net_set_tailscale(bool on){ printf("set_tailscale: %d\n",on); }
bool net_tailscale_enabled(void){ return false; }
void net_scan_wifi(void){ printf("scan_wifi\n"); }
void net_join_wifi(const char *s,const char *p){ printf("join: '%s' '%s'\n",s,p); }
void net_toggle_home(const char *s){ printf("toggle_home: %s\n",s); }
void net_load_threads(void){ printf("load_threads\n"); }
void net_select_thread(const char *i){ printf("select_thread: '%s'\n",i); }
void audio_start(void){ printf("audio_start\n"); }
void audio_stop(bool s){ printf("audio_stop: %d\n",s); }
float audio_level(void){ return (now/60)%5/5.0f; }
void audio_hush(void){ printf("audio_hush\n"); }
static bool speak_on=true, boot=false;
bool net_speak_enabled(void){ return speak_on; }
void net_set_speak(bool on){ speak_on=on; printf("set_speak: %d\n",on); }
int bsp_user_button_init(void){ return 0; }
int bsp_button_get_pressed(int b, bool *p){ (void)b; *p=boot; return 0; }
static void press(int ms){ boot=true; run(ms); boot=false; run(300); }

int main(void){
    lv_init(); lv_tick_set_cb(tick);
    lv_display_t *d=lv_display_create(360,360);
    lv_display_set_color_format(d,LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d,buf,NULL,sizeof buf,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d,flush);
    lv_indev_t *in=lv_indev_create(); lv_indev_set_type(in,LV_INDEV_TYPE_POINTER); lv_indev_set_read_cb(in,read_cb);
    ui_init(); run(200);
    ui_status("MyHomeWiFi");
    ui_chat(PET_IDLE,""); run(1500); shot("00_idle");
    ui_chat(PET_HAPPY,"All 42 tests pass now. I fixed the date parsing bug in the invoice export and committed it on a new branch.");
    run(1800); shot("01_reply");
    tap(180,104); run(1500); shot("01b_tapped_away");   /* tap the orb: message put away */
    tap(180,164); run(1500); shot("01c_tapped_back");
    run(46000); shot("01d_after_45s");
    ui_chat(PET_HAPPY,"All 42 tests pass now."); ui_speaking(true); run(900); shot("01e_speaking"); ui_speaking(false);
    tap(272,72); run(300); shot("01f_speaker_off"); tap(272,72); run(100);
    printf("-- BOOT tap on home\n"); press(100); shot("01g_boot_tap");
    printf("-- BOOT tap in settings\n"); tap(108,298); run(300); press(100); shot("01h_back_from_settings");
    printf("-- BOOT hold in settings\n"); tap(108,298); run(300); boot=true; run(700); shot("01i_boot_hold"); boot=false; run(300);
    px=180;py=308;down=true; run(900); shot("02_listening"); down=false; run(200);
    ui_confirm("Please run the tests again and tell me if anything fails."); run(300); shot("03_confirm");
    tap(236,289); run(200);                       /* Send */
    tap(252,298); run(300); shot("04_quick");     /* keyboard button */
    tap(180,84); run(300); shot("05_keyboard");   /* Type it */
    tap(36,140); tap(180,230); tap(180,230);      /* some letters */
    shot("06_typed");
    /* find OK key: bottom row, right side */
    tap(282,272); run(200); shot("07_after_ok");
    tap(108,298); run(300); shot("08_settings");   /* gear */
    tap(266,89); run(300);                        /* switch */
    ui_tailscale(true,"Sign in: scan the code"); run(100); shot("09_switch_on");
    ui_login_qr("https://login.tailscale.com/a/0123456789abcdef"); run(300); shot("10_qr");
    tap(180,322); run(300);                       /* close */
    tap(108,298); run(300); tap(180,178); run(300);/* gear, Wi-Fi */
    static const char ss[4][33]={"MyHomeWiFi","Cafe Guest","A very long network name 5GHz","Phone hotspot"};
    static const bool sv[4]={true,false,false,true}, hm[4]={true,false,false,false};
    ui_wifi_list(ss,sv,hm,4); run(300); shot("11_wifi");
    tap(180,136); run(300); shot("12_password");  /* second network */
    tap(36,140); tap(282,272); run(300);
    tap(108,298); run(300); tap(180,236); run(300);/* gear, Chats */
    static const char ids[2][64]={"a","b"}; static const char tt[2][48]={"Pablo chat","Fix the invoice export"}; static const bool cur[2]={true,false};
    ui_thread_list(ids,tt,cur,2); run(300); shot("13_chats");
    tap(180,136); run(300);                       /* second row */
    ui_chat(PET_THINK,"You: run the tests\n\nThinking..."); run(500); shot("14_thinking");
    ui_chat(PET_SAD,"This isn't your home Wi-Fi. Turn on Tailscale in settings."); run(300); shot("15_error");
    puts("done");
    return 0;
}
