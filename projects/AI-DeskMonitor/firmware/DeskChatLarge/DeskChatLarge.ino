// ESP32-S3 N16R8 | ST7789 240x240 | LovyanGFX
#define LGFX_USE_V1
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <WiFi.h>
#include <WiFiUdp.h>
#include "secrets.h"
constexpr int VIEW = 7; // Use 7 for the prism or 3 for direct viewing.

class TankLCD : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789 panelDev;
  lgfx::Bus_SPI spiDev;
public:
  TankLCD() {
    auto b = spiDev.config();
    b.spi_host = SPI2_HOST;
    b.spi_mode = 0;
    b.freq_write = 40000000;
    b.dma_channel = SPI_DMA_CH_AUTO;
    b.pin_sclk = 12; b.pin_mosi = 11; b.pin_miso = -1; b.pin_dc = 9;
    spiDev.config(b);
    panelDev.setBus(&spiDev);
    auto p = panelDev.config();
    p.pin_cs = 10; p.pin_rst = 8;
    p.memory_width = 240; p.memory_height = 320;
    p.panel_width = 240; p.panel_height = 240;
    p.offset_x = 0; p.offset_y = 0; p.offset_rotation = 0;
    p.invert = true; p.rgb_order = false; p.readable = false;
    p.bus_shared = false;
    panelDev.config(p);
    setPanel(&panelDev);
  }
};
TankLCD lcd;

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
struct Row { char state; unsigned long secs; char title[256]; };
struct Frame {
  Row rows[3];
  int count,percent,minutes,stale;
  bool parse(char *s){
    count=0;
    if(strncmp(s,"DS1\n",4))return false;
    int n=0;
    if(sscanf(s+4,"%3d %6d %1d%n",&percent,&minutes,&stale,&n)!=3 || n<=0 || s[4+n]!='\n')return false;
    if(percent < -1 || percent>100 || minutes<0 || minutes>10100 || stale<0 || stale>1)return false;
    s+=5+n;
    while(*s){
      if(count>=3 || !strchr("WESIHUC",s[0]) || s[1]!='\t')return false;
      Row &r=rows[count];
      r.state=*s; s+=2;
      char *end=nullptr;
      r.secs=strtoul(s,&end,10);
      if(end==s || *end!='\t' || r.secs>31536000)return false;
      s=end+1;
      end=strchr(s,'\n');
      if(!end || end==s || end-s>=256)return false;
      memcpy(r.title,s,end-s);r.title[end-s]=0;
      s=end+1;
      ++count;
    }
    return true;
  }
};

WiFiUDP linkUdp;
LGFX_Sprite screen(&lcd);
Frame page={},candidate={};
char dataIn[1024];
bool listening=false,seen=false;
uint32_t lastData=0,lastPaint=0,lastRetry=0;
const uint16_t DESK_BG=0x0863, DESK_CARD=0x1105, DESK_TEAL=0x47B7, DESK_WHITE=0xF7FF, DESK_MUTED=0x9596, DESK_GOLD=0xFE87;
void label(int x,int y,const char *s,int size,uint16_t color){
  screen.setFont(&fonts::Font0);
  screen.setTextSize(size);
  screen.setTextColor(color);
  screen.setCursor(x,y);
  screen.print(s);
}
// The PC sends whole seconds. Advance between packets without resetting
// the local clock on duplicate samples or on routine Wi-Fi jitter.
struct DeskClock {
  uint32_t anchor, frozen, lastTitle;
  unsigned long baseSec;
  bool running;
  unsigned long elapsed(uint32_t t) const {
    return baseSec + (uint32_t)(t-anchor)/1000UL;
  }
};
DeskClock clocks[3]={};
void acceptFrame(uint32_t now){
  const bool fresh=seen && (uint32_t)(now-lastData)<7000;
  for(int i=0;i<candidate.count;i++){
    Row &r=candidate.rows[i];
    DeskClock &clk=clocks[i];
    bool prior=fresh && i<page.count;
    if(!prior || strcmp(page.rows[i].title,r.title))clk.lastTitle=now;
    if(r.state=='W'){
      bool restart=!prior || !clk.running;
      if(!restart && page.rows[i].state=='W' && r.secs<page.rows[i].secs)restart=true;
      if(restart || r.secs>clk.elapsed(now)+1 || clk.elapsed(now)>r.secs+3){
        clk.anchor=now;clk.baseSec=r.secs;
      }
      clk.running=true;
    }else if(r.state=='C'){
      if(!prior || !clk.running){clk.running=false;clk.frozen=0;}
      else if(page.rows[i].state!='C')clk.frozen=clk.elapsed(now);
    }else clk.running=false;
  }
  page=candidate;lastData=now;seen=true;
}
void drawName(int y,const char *s,uint32_t age){
  screen.setTextSize(1);screen.setFont(&fonts::efontCN_24);
  screen.setTextColor(DESK_WHITE);
  const int width=screen.textWidth(s);
  int shift=0;
  if(width>220){
    const int limit=width-220;
    const int step=(age/36)%(limit+84);
    shift=constrain(step-42,0,limit);
  }
  screen.setClipRect(10,y,220,27);
  screen.setCursor(10-shift,y);screen.print(s);screen.clearClipRect();
}
void middle(int y,const char *s,int size,uint16_t color){
  label((240-6*size*(int)strlen(s))/2,y,s,size,color);
}
void renderClock(unsigned long sec,uint32_t frac,bool ticking){
  char digits[28];
  if(sec<3600){
    snprintf(digits,sizeof(digits),"%02lu:%02lu",sec/60,sec%60);
    if(ticking){
      label(9,167,digits,6,DESK_WHITE);
      char tenths[3]={'.',(char)('0'+frac/100),0};
      label(190,190,tenths,3,DESK_TEAL);
    }else middle(167,digits,6,DESK_WHITE);
  }else{
    snprintf(digits,sizeof(digits),"%02lu:%02lu:%02lu",sec/3600,sec/60%60,sec%60);
    middle(174,digits,strlen(digits)>9?3:4,DESK_WHITE);
  }
  if(ticking){
    screen.fillRect(10,227,220,4,DESK_CARD);
    int pixels=frac*220UL/1000;
    if(pixels)screen.fillRect(10,227,pixels,4,DESK_TEAL);
  }
}
void paint(){
  uint32_t now=millis();
  screen.fillSprite(DESK_BG);
  bool live=listening && seen && (uint32_t)(now-lastData)<7000;
  char text[64];
  if(!live){
    middle(14,"CHAT",3,DESK_TEAL);
    if(listening){
      middle(66,"ESP32 IP",2,DESK_MUTED);
      const String ip=WiFi.localIP().toString();
      middle(99,ip.c_str(),ip.length()<=13?3:2,DESK_WHITE);
      middle(161,seen?"Reconnecting...":"Waiting for PC",2,DESK_GOLD);
      middle(207,"UDP 42817",2,DESK_MUTED);
    }else{
      middle(82,"Connecting...",2,DESK_GOLD);
      middle(137,"2.4 GHz WiFi",2,DESK_WHITE);
      middle(178,"Check password",2,DESK_MUTED);
    }
  }else{
    screen.fillRoundRect(4,3,232,56,8,DESK_CARD);
    label(11,8,"WEEK",2,DESK_MUTED);
    label(97,8,page.stale?"CACHED":"RESET IN",2,page.stale?DESK_GOLD:DESK_MUTED);
    if(page.percent<0)strcpy(text,"--");else snprintf(text,sizeof(text),"%d%%",page.percent);
    label(10,26,text,3,DESK_TEAL);
    int m=page.minutes;
    if(page.percent<0)strcpy(text,"--");
    else snprintf(text,sizeof(text),"%dd %02dh %02dm",m/1440,m/60%24,m%60);
    label(97,30,text,2,DESK_WHITE);
    if(page.percent>0)screen.fillRect(10,53,220*page.percent/100,4,DESK_TEAL);
    for(int i=0;i<page.count;i++){
      Row &r=page.rows[i];
      const DeskClock &clk=clocks[i];
      bool single=page.count==1;
      int y=single?76:(page.count==2?72+i*84:63+i*59);
      drawName(y,r.title,now-clk.lastTitle);
      const char *status=r.state=='W'?"Working":r.state=='E'?"Ended":r.state=='I'?"Idle":r.state=='H'?"Hidden":r.state=='C'?"Checking":"Unknown";
      uint16_t c=r.state=='W'?DESK_TEAL:r.state=='E'?DESK_GOLD:DESK_MUTED;
      bool ticking=r.state=='W';
      bool timed=ticking||r.state=='E'||(r.state=='C'&&clk.running);
      unsigned long sec=ticking?clk.elapsed(now):(r.state=='C'?clk.frozen:r.secs);
      uint32_t frac=(uint32_t)(now-clk.anchor)%1000UL;
      if(single){
        middle(119,status,3,c);
        if(timed)renderClock(sec,frac,ticking);
        else middle(177,r.state=='I'?"Ready for a chat":"Check chat window",2,DESK_MUTED);
      }else{
        int top=y+(page.count==2?37:29);
        screen.fillCircle(14,top+7,4,c);
        label(24,top,status,2,c);
        if(timed){
          if(sec<3600)snprintf(text,sizeof(text),"%02lu:%02lu",sec/60,sec%60);
          else snprintf(text,sizeof(text),"%luh%02lum",sec/3600,sec/60%60);
          label(230-12*(int)strlen(text),top,text,2,DESK_WHITE);
        }
        if(i+1<page.count)screen.drawFastHLine(10,top+22,220,DESK_CARD);
      }
    }
    if(!page.count)middle(120,"No chat selected",2,DESK_GOLD);
  }
  screen.pushSprite(0,0);
}
void setup(){
  Serial.begin(115200);lcd.init();lcd.setRotation(VIEW);
  screen.setColorDepth(16);screen.setPsram(true);
  if(!screen.createSprite(240,240)){lcd.fillScreen(TFT_RED);while(true)delay(1000);}
  screen.setTextWrap(false);paint();
  WiFi.persistent(false);WiFi.mode(WIFI_STA);WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_NAME,WIFI_PASS);lastRetry=millis();
}
void loop(){
  if(WiFi.status()!=WL_CONNECTED){
    if(listening){linkUdp.stop();listening=false;seen=false;}
    if(millis()-lastRetry>25000){WiFi.reconnect();lastRetry=millis();}
  }else{
    if(!listening){listening=linkUdp.begin(42817);if(listening)Serial.println(WiFi.localIP());}
    int n=linkUdp.parsePacket();
    if(n>0){
      int len=linkUdp.read((uint8_t*)dataIn,sizeof(dataIn)-1);
      if(len==n && len>0){
        dataIn[len]=0;
        bool hello=!strcmp(dataIn,"DESK?");
        if(hello||candidate.parse(dataIn)){
          if(!hello){acceptFrame(millis());}
          linkUdp.beginPacket(linkUdp.remoteIP(),linkUdp.remotePort());
          linkUdp.print(hello?"DESK!":"OK");linkUdp.endPacket();
        }
      }
    }
  }
  if(millis()-lastPaint>=35){lastPaint=millis();paint();}
  delay(4);
}
