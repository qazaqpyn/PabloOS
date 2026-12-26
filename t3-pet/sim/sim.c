// Runs the real screen code on the Mac: touches it like a finger would, checks what it asks
// the board to do, and saves pictures of the screens.
#include <stdarg.h>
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
static void tap(int x,int y){ px=x;py=y;down=true; run(90); down=false; run(250); }
static void hold(int x,int y,int ms){ px=x;py=y;down=true; run(ms); down=false; run(250); }
static void swipe(int x0,int y0,int x1,int y1){
    px=x0;py=y0;down=true; run(70);
    for(int i=1;i<=8;i++){ px=x0+(x1-x0)*i/8; py=y0+(y1-y0)*i/8; run(34); }
    down=false; run(500);
}
static void swipe_right(void){ swipe(100,180,270,184); }
/* the label with these words on the current screen */
static lv_obj_t *find(lv_obj_t *o, const char *text){
    if(lv_obj_has_flag(o,LV_OBJ_FLAG_HIDDEN)) return NULL;
    if(lv_obj_check_type(o,&lv_label_class) && !strcmp(lv_label_get_text(o),text)) return o;
    for(int i=(int)lv_obj_get_child_count(o)-1;i>=0;i--){ lv_obj_t *f=find(lv_obj_get_child(o,i),text); if(f) return f; }
    return NULL;
}
/* scrolls a list until the row is comfortably on screen, then taps it */
static void tap_row(const char *name){
    for(int tries=0;tries<30;tries++){
        lv_obj_t *l=find(lv_screen_active(),name);
        if(!l) break;
        lv_area_t a; lv_obj_get_coords(l,&a); int y=(a.y1+a.y2)/2;
        if(y>=85 && y<=255){ tap(180,y); return; }
        if(y>255) swipe(180,220,180,150); else swipe(180,130,180,200);
        run(600);
    }
    printf("FAIL no row '%s'\n",name); exit(1);
}
static void shot(const char *name){ lv_obj_invalidate(lv_screen_active()); lv_refr_now(NULL); char f[64]; snprintf(f,sizeof f,"%s.raw",name); FILE *o=fopen(f,"wb"); fwrite(fb,2,360*360,o); fclose(o); }

/* stubs that record what the screen asked for */
static char calls[4096];
static int failures;
static void note(const char *fmt, ...){
    va_list a; va_start(a,fmt); size_t n=strlen(calls); vsnprintf(calls+n,sizeof calls-n,fmt,a); va_end(a);
    strncat(calls,"; ",sizeof calls-strlen(calls)-1);
}
/* Checks what has been asked for since the last check. "" means nothing at all. */
static void expect(const char *what, const char *wanted){
    bool ok = wanted[0] ? strstr(calls,wanted)!=NULL : !calls[0];
    if(!ok){ failures++; printf("FAIL %s: wanted '%s', got '%s'\n",what,wanted,calls); }
    else printf("ok   %s\n",what);
    calls[0]=0;
}
prefs_t prefs = PREFS_DEFAULT;
static bool ts, boot;
static int bright;
void net_save_prefs(void){ note("save"); }
void net_send_text(const char *t){ note("send_text '%s'",t); }
void net_send_voice(int16_t *s,size_t n){ (void)n; free(s); }
void net_replay(void){ note("replay"); }
void net_send_brain(void){ note("brain %d",prefs.brain); }
void net_set_clock(int s){ note("set_clock %02d:%02d",s/3600,s/60%60); }
void net_set_tailscale(bool on){ ts=on; note("tailscale %d",on); }
bool net_tailscale_enabled(void){ return ts; }
void net_scan_wifi(void){ note("scan"); }
void net_join_wifi(const char *s,const char *p){ note("join '%s' '%s'",s,p); }
void net_toggle_home(const char *s){ note("toggle_home '%s'",s); }
void net_forget_wifi(const char *s){ note("forget '%s'",s); }
void net_load_chats(int offset){ note("load_chats %d",offset); }
void net_select_thread(const char *i){ note("select '%s'",i); }
void net_load_sessions(void){ note("load_sessions"); }
void net_open_session(const char *i){ note("open_session '%s'",i); }
void net_speak_session(const char *i){ note("speak_session '%s'",i); }
static const session_t demo[3]={{"s-0","ESP32 pet","ai","Claude","working"},{"s-1","A very long session name about the gateway","infra","Claude","waiting"},{"s-2","Deploy","infra","T3 Code","idle"}};
void audio_start(bool tapped){ note("audio_start %d",tapped); }
void audio_stop(bool s){ note("audio_stop %d",s); }
void audio_hush(void){ note("hush"); }
void audio_chime(void){ note("chime"); }
float audio_level(void){ return (now/60)%5/5.0f; }
int bsp_display_brightness_set(int p){ bright=p; return 0; }
void esp_restart(void){ note("restart"); }
int bsp_user_button_init(void){ return 0; }
int bsp_button_get_pressed(int b, bool *p){ (void)b; *p=boot; return 0; }
static void press(int ms){ boot=true; run(ms); boot=false; run(300); }

static const char ssids[9][33]={"MyHomeWiFi","Cafe Guest","My phone","A very long network name that will not fit","Office","Library","Flat 12","Airport Free","Printer-setup"};
static const bool saved[9]={1,0,1}, home_net[9]={1,0,0};
static void give_wifi(void){ ui_wifi_list(ssids,saved,home_net,9); run(300); }
static void give_chats(int offset, bool more){
    static const char *const names[5]={"Invoice export","Website copy","Trip plan","Bug in login","Release notes for the autumn update"};
    char ids[CHAT_PAGE][64], titles[CHAT_PAGE][48], ages[CHAT_PAGE][8]; bool cur[CHAT_PAGE];
    for(int i=0;i<CHAT_PAGE;i++){ int n=offset+i; snprintf(ids[i],64,"id-%d",n); snprintf(titles[i],48,"%s",names[n%5]);
        snprintf(ages[i],8,n?"%d h":"now",n); cur[i]=n==0; }
    ui_chats(ids,titles,ages,cur,CHAT_PAGE,offset,more); run(200);
}
#define REPLY "All 42 tests pass. I fixed the date bug and put it on a new branch."

int main(void){
    lv_init(); lv_tick_set_cb(tick);
    lv_display_t *d=lv_display_create(360,360);
    lv_display_set_color_format(d,LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d,buf,NULL,sizeof buf,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d,flush);
    lv_indev_t *in=lv_indev_create(); lv_indev_set_type(in,LV_INDEV_TYPE_POINTER); lv_indev_set_read_cb(in,read_cb);
    ui_init(); run(300);
    ui_status("MyHomeWiFi"); ui_clock(14*3600+32*60); ui_battery(72,false); run(1500); shot("01_home"); calls[0]=0;

    /* talk: tap Pablo, tap again when done */
    tap(180,164); run(1200); shot("02_listening"); expect("tap Pablo starts listening","audio_start 1");
    tap(180,164); run(900); shot("03_transcribing"); expect("tap again sends it","audio_stop 1");
    ui_confirm("Run the tests again and tell me if anything fails."); run(400); shot("04_confirm");
    tap(242,276); run(1200); shot("05_thinking"); expect("Send","send_text 'Run the tests again");
    ui_reply(REPLY,true); run(1500); shot("06_reply");
    tap(122,290); expect("Again replays","replay");
    ui_speaking(true); run(700); shot("07_speaking"); tap(180,76); expect("tap Pablo stops him speaking","hush"); ui_speaking(false); run(200);
    tap(238,290); expect("mic answers","audio_start 1");
    tap(180,320); expect("X cancels listening","audio_stop 0");

    tap(180,164); run(200); calls[0]=0; swipe_right(); expect("swipe right cancels listening","audio_stop 0");
    ui_confirm("Delete everything."); run(400); calls[0]=0; tap(118,276); run(300); expect("Cancel sends nothing","");

    ui_ask("Should I push the changes to GitHub?"); run(1500); shot("08_ask");
    tap(242,288); expect("Yes","send_text 'Yes, go ahead.'");
    ui_ask("Should I push the changes to GitHub?"); run(400); tap(118,288); expect("No","send_text 'No.'");
    ui_clear(); run(300); calls[0]=0;

    /* quick controls */
    swipe(180,110,180,290); shot("09_quick"); expect("swipe down only opens quick controls","");
    tap(122,100); expect("sound off","hush");
    if(prefs.replies!=REPLY_TEXT){ failures++; puts("FAIL sound toggle"); }
    tap(122,100); tap(238,100); if(prefs.mic){ failures++; puts("FAIL mic toggle"); }
    run(300); shot("10_quick_muted");
    tap(180,320); calls[0]=0; tap(180,164); run(800); shot("11_muted_note"); expect("muted mic does not record","");
    swipe(180,150,180,330); tap(238,100); tap(238,214); run(400); shot("12_say"); expect("unmute, then Type","save");
    tap_row("Yes, go ahead"); expect("quick reply Yes","send_text 'Yes, go ahead.'");
    ui_clear(); run(300);

    swipe(180,290,180,90); calls[0]=0; tap(180,95); run(400); shot("13_keyboard");
    tap(36,140); tap(36,140); swipe_right(); expect("swipe right leaves the keyboard","");
    swipe_right(); ui_clear(); run(300);

    /* chats: rows, then more as you scroll */
    tap(248,296); expect("chats button loads the first page","load_chats 0");
    give_chats(0,true); shot("14_chats");
    swipe(180,250,180,80); expect("scrolling to the end asks for older ones","load_chats 8");
    give_chats(8,true); swipe(180,250,180,80); swipe(180,250,180,80); shot("15_chats_scrolled"); calls[0]=0;
    give_chats(16,false); swipe(180,100,180,260); for(int i=0;i<8;i++) swipe(180,100,180,260);
    calls[0]=0; tap(180,163); expect("New chat","select ''");
    ui_clear(); run(300);
    tap(248,296); give_chats(0,false); calls[0]=0; tap(180,233); expect("open a chat","select 'id-0'");
    ui_reply("Here is where we were.",false); run(600); shot("16_opened_chat");
    swipe_right(); calls[0]=0;

    /* settings */
    tap(112,296); run(300); shot("17_settings");
    tap_row("Tailscale"); expect("Tailscale on","tailscale 1");
    ui_tailscale(true,"Sign in: scan the code"); run(100); shot("18_tailscale_on");
    ui_login_qr("https://login.tailscale.com/a/0123456789abcdef"); run(400); shot("19_qr");
    tap(180,322); run(300); ui_tailscale(true,"Connected: 100.64.0.1"); run(100);
    tap_row("Volume"); run(300); shot("20_volume"); tap(122,232); tap(122,232); run(200);
    if(prefs.volume!=60){ failures++; printf("FAIL volume %d\n",prefs.volume); }
    tap(238,232); if(prefs.volume!=70){ failures++; printf("FAIL volume %d\n",prefs.volume); }
    swipe_right(); run(200); calls[0]=0;
    tap_row("Replies"); if(prefs.replies!=REPLY_TEXT){ failures++; puts("FAIL replies row"); }
    tap_row("Replies"); if(prefs.replies!=REPLY_VOICE){ failures++; puts("FAIL replies voice"); }
    swipe_right(); ui_reply(REPLY,true); run(1500); shot("21_voice_only"); swipe_right(); prefs.replies=REPLY_BOTH;
    tap(112,296); run(200);
    tap_row("Screen"); run(300); shot("22_screen"); tap(122,182); if(prefs.brightness!=70 || bright!=70){ failures++; printf("FAIL brightness %d\n",prefs.brightness); }
    tap(180,262); if(prefs.rest!=2){ failures++; printf("FAIL rest time %d\n",prefs.rest); } prefs.rest=1;
    swipe_right(); calls[0]=0;
    ui_clock(14*3600+32*60+40);
    tap_row("Time"); run(300); shot("38_time"); expect("opening Time changes nothing","");
    tap(122,82); expect("hour up","set_clock 15:32");
    if(prefs.mac_time){ failures++; puts("FAIL setting by hand leaves Mac sync on"); }
    tap(238,206); expect("minute down","set_clock 15:31");
    calls[0]=0; hold(238,82,1200); if(!strstr(calls,"set_clock 15:35")){ failures++; printf("FAIL holding does not repeat: %s\n",calls); } calls[0]=0;
    run(1000); shot("39_time_by_hand");
    tap(180,265); if(!prefs.mac_time){ failures++; puts("FAIL Mac sync does not come back on"); }
    swipe_right(); calls[0]=0;
    tap_row("Brain"); expect("Brain","brain 1");
    shot("23_settings_end");
    tap_row("About"); run(400); shot("24_about");
    swipe_right(); run(300);
    tap_row("Colour"); run(300); if(prefs.colour!=1){ failures++; printf("FAIL colour %d\n",prefs.colour); }
    shot("25_amber_settings");
    swipe_right(); run(1200); shot("26_amber_home"); prefs.colour=0;
    ui_reply("This is a much longer answer. It goes on about the failing test, what caused it, how the date "
             "parsing was changed, which files were touched and what still needs a look before merging.",true);
    run(1200); swipe(180,200,180,130); run(600); shot("27_long_reply_scrolled"); swipe_right(); calls[0]=0;
    tap(112,296); run(200);

    /* Wi-Fi */
    calls[0]=0; swipe(180,100,180,260); tap_row("Wi-Fi"); expect("Wi-Fi scans","scan"); run(200); shot("26_wifi_looking");
    give_wifi(); shot("27_wifi");
    tap(212,34); expect("rescan at the top","scan"); give_wifi();
    hold(180,103,900); run(300); shot("28_network"); expect("holding a saved network does not join","");
    tap(118,176); expect("Make/Not home","toggle_home 'MyHomeWiFi'");
    give_wifi(); hold(180,103,900); tap(242,176); expect("Forget","forget 'MyHomeWiFi'");
    give_wifi(); tap(180,173); run(400); shot("29_password"); expect("unsaved network asks for a password","");
    swipe_right(); run(300); tap(180,103); expect("saved network joins","join 'MyHomeWiFi' ''");
    ui_note(PET_IDLE,"Wi-Fi connected."); run(800); shot("30_connected");
    run(9000); shot("31_note_gone");

    /* errors, BOOT button, resting */
    ui_note(PET_SLEEP,"This isn't your home Wi-Fi. Turn on Tailscale in settings."); run(900); shot("32_offline");
    press(100); run(300); calls[0]=0;
    boot=true; run(900); shot("33_boot_hold"); boot=false; run(400); expect("holding BOOT records, letting go sends","audio_stop 1");
    ui_clear(); run(300); calls[0]=0;
    tap(112,296); press(120); expect("tapping BOOT throws the sound away","audio_stop 0");
    run(61000); shot("34_rest");
    if(bright>=prefs.brightness){ failures++; puts("FAIL rest does not dim"); }
    tap(180,200); run(1500); shot("35_woken"); if(bright!=prefs.brightness){ failures++; puts("FAIL wake brightness"); }
    ui_reply(REPLY,true); run(61000); ui_reply("A newer reply arrived while resting.",true); run(1500); shot("36_woken_by_reply");

    /* edge cases */
    swipe_right(); run(200); tap(180,164); run(300); ui_reply("Arrived while you were talking.",true); run(900);
    shot("37_reply_while_listening");
    if(!find(lv_screen_active(),"Listening...")){ failures++; puts("FAIL a reply repainted the Listening screen"); }
    swipe_right(); run(300);
    if(!find(lv_screen_active(),"Arrived while you were talking.")){ failures++; puts("FAIL the reply is lost after cancelling"); }
    swipe_right(); run(61000); ui_note(PET_SLEEP,"I can't reach your Mac. Is the bridge running?"); run(500);
    if(!find(lv_screen_active(),"Tap to wake")){ failures++; puts("FAIL going offline woke the screen"); }
    calls[0]=0; boot=true; run(900); expect("holding BOOT talks from rest","audio_start 0");
    if(!find(lv_screen_active(),"Let go when done")){ failures++; puts("FAIL no Listening screen from rest"); }
    boot=false; run(400); expect("letting go sends","audio_stop 1");

    /* screen off: a BOOT tap on the first screen */
    ui_clear(); run(300); swipe_right(); run(300);
    tap(112,296); run(200); press(100);
    if(bright==0){ failures++; puts("FAIL a tap in settings turned the screen off"); }
    if(!find(lv_screen_active(),"Tap me to talk")){ failures++; puts("FAIL a tap in settings did not go back"); }
    press(100); if(bright!=0){ failures++; printf("FAIL tap on the first screen leaves it lit (%d)\n",bright); }
    calls[0]=0; tap(180,164); swipe(180,110,180,290); tap(112,296); expect("touches do nothing while off","");
    run(61000); if(bright!=0 || find(lv_screen_active(),"Tap to wake")){ failures++; puts("FAIL off turned into resting"); }
    ui_reply("News while the screen was off.",true); run(900);
    if(bright!=0){ failures++; puts("FAIL a reply lit the screen"); }
    press(100); if(bright!=prefs.brightness){ failures++; printf("FAIL tap does not wake (%d)\n",bright); }
    if(!find(lv_screen_active(),"News while the screen was off.")){ failures++; puts("FAIL the reply is not shown on waking"); }
    swipe_right(); run(300); press(100); ui_confirm("Run the tests."); run(500);
    if(bright!=0){ failures++; puts("FAIL the check-words screen lit up"); }
    press(100); if(!find(lv_screen_active(),"Send this?")){ failures++; puts("FAIL the check-words screen is lost"); }
    swipe_right(); run(300); press(100); calls[0]=0;
    boot=true; run(900); expect("holding BOOT talks from a dark screen","audio_start 0");
    if(bright!=prefs.brightness || !find(lv_screen_active(),"Let go when done")){ failures++; puts("FAIL holding did not wake"); }
    boot=false; run(400);

    /* battery and charging */
#define SEE(text, what) if(!find(lv_screen_active(),text)){ failures++; puts("FAIL " what); } else puts("ok   " what)
#define GONE(text, what) if(find(lv_screen_active(),text)){ failures++; puts("FAIL " what); } else puts("ok   " what)
    ui_clear(); run(300); swipe_right(); run(300);
    GONE(LV_SYMBOL_CHARGE " 72%", "home shows nothing about the battery off charge");
    ui_battery(72,true); run(900); shot("40_home_charging"); SEE(LV_SYMBOL_CHARGE " 72%", "home shows charging");
    ui_battery(73,true); run(300); SEE(LV_SYMBOL_CHARGE " 73%", "the level on home keeps up");
    tap(112,296); run(900); shot("41_settings_charging"); SEE("Charging 73%", "Settings shows charging");
    ui_battery(73,false); run(300); SEE("73%", "Settings drops the word when unplugged");
    GONE("Charging 73%", "Settings no longer says charging");
    ui_battery(73,true); run(300); tap_row("Battery"); run(400); SEE("Restart", "the battery row opens About");
    shot("42_about_charging"); swipe_right(); run(300); swipe_right(); run(61000);
    shot("43_rest_charging"); SEE(LV_SYMBOL_CHARGE " Charging 73%", "resting shows charging");
    ui_battery(74,false); run(900); shot("44_rest_battery"); SEE("74%", "resting shows the level off charge");
    GONE(LV_SYMBOL_CHARGE " Charging 74%", "resting no longer says charging");
    tap(180,200); run(900); ui_battery(-1,false); run(300); tap(112,296); run(300);
    SEE("None", "no battery"); swipe_right(); run(300); ui_battery(72,false);

    /* a phone's curly quote is drawn as a plain one */
    ui_status("Anna\xE2\x80\x99s iPhone"); run(300); SEE("Anna's iPhone", "curly quote on home"); shot("45_curly");
    {
        static const char names[1][33]={"Anna\xE2\x80\x99s iPhone"}; static const bool no[1]={0};
        swipe(180,100,180,260); run(300); tap(180,265); run(100); swipe_right(); run(300);
        tap(112,296); run(300); tap_row("Wi-Fi"); ui_wifi_list(names,no,no,1); run(600); shot("46_wifi_phone");
        SEE("Anna's iPhone", "curly quote in the list"); swipe_right(); run(300); swipe_right(); run(300);
    }

    /* other sessions */
    ui_clear(); run(300); swipe_right(); run(300);
    tap(248,296); give_chats(0,false); shot("47_chats_with_sessions"); calls[0]=0;
    tap(180,95); run(200); expect("Sessions row loads the list","load_sessions");
    ui_sessions(demo,3); run(400); shot("48_sessions"); SEE("T3 Code","sessions are grouped"); SEE("ai - working","folder and state under the name");
    tap_row("ESP32 pet"); expect("tapping a session opens it","open_session 's-0'");
    if(!ui_session("s-0","Web access is on and the test passed.")){ failures++; puts("FAIL summary refused"); }
    run(400); shot("49_session"); SEE("Web access is on and the test passed.","the summary is shown");
    tap(180,264); expect("Again reads it once more","speak_session 's-0'");
    swipe_right(); expect("back from a session quiets it","hush"); ui_sessions(demo,3); run(300);
    if(ui_session("s-0","late")){ failures++; puts("FAIL a late summary was taken"); }
    swipe_right(); run(300); swipe_right(); run(300); calls[0]=0;
    ui_session_event(&demo[2]); run(500); shot("50_finished"); expect("a finished session chimes","chime"); SEE("finished","the notice shows");
    tap(180,200); expect("tap hears it","open_session 's-2'"); swipe_right(); run(300); swipe_right(); run(300); swipe_right(); run(300);
    ui_session_event(&demo[1]); run(500); shot("51_needs_you"); SEE("needs you","a waiting session says so"); tap(180,320); calls[0]=0;
    prefs.alerts=0; ui_session_event(&demo[2]); run(300); expect("alerts off stays quiet",""); GONE("finished","no notice with alerts off"); prefs.alerts=1;
    tap(180,164); run(300); calls[0]=0; ui_session_event(&demo[2]); run(300); expect("no chime while listening",""); swipe_right(); run(300);

    printf(failures?"%d FAILURES\n":"all checks passed\n",failures);
    return failures!=0;
}
