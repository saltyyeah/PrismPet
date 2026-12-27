// FishWeather | ESP32-S3 N16R8 + ST7789 + GY-521
// Arduino IDE: ESP32S3 Dev Module, OPI PSRAM, LovyanGFX
#define LGFX_USE_V1
#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include <esp_http_client.h>
#include <esp_crt_bundle.h>
#include "secrets.h"
// Shanghai, UTC+8. Change latitude and longitude for another location.
static const char WEATHER_URL[] = "https://api.open-meteo.com/v1/forecast?latitude=31.2304&longitude=121.4737&current=temperature_2m,weather_code";
#include <LovyanGFX.hpp>
#include <Wire.h>
#include <Preferences.h>
#include <math.h>
constexpr float CRUISE = 0.5f;  // Cruising speed multiplier
constexpr float CHASE = 32;     // Chase speed in pixels per second
constexpr float NOTICE = 48;    // Food detection range in pixels
constexpr float BITE = 4;       // Bite distance in pixels
constexpr float TAP_G = 0.18f;  // Lower thresholds increase tap sensitivity.
constexpr int VIEW = 7;         // Mirror the image for the prism.
constexpr uint8_t MPU = 0x68;   // I2C address, distinct from the device ID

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
LGFX_Sprite canvas(&lcd);
QueueHandle_t taps;

// Discard failed reads to avoid accidental feeding.
bool readMPU(uint8_t reg, uint8_t *data, size_t n) {
  Wire.beginTransmission(MPU);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(MPU,n) != n) return false;
  for (size_t i=0; i<n; i++) data[i] = Wire.read();
  return true;
}
bool writeMPU(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(MPU);
  Wire.write(reg); Wire.write(value);
  return Wire.endTransmission() == 0;
}
bool wakeMPU() {
  uint8_t id;
  if (!readMPU(0x75,&id,1)) return false;
  Serial.printf("ID=0x%02X\n",id);
  if (id!=0x70 && id!=0x68) return false;
  if (!writeMPU(0x6B,0x01)) return false;
  delay(100);
  if (!writeMPU(0x6C,0) || !writeMPU(0x1C,0x08)) return false; // +/-4g
  return id!=0x70 || writeMPU(0x1D,0x02);
}

// X points right by default. Tilt right and send r to learn the mounting orientation.
constexpr float WATER_GAIN=100.0f;
constexpr float DAMPING=3.0f;
QueueHandle_t motionQ;
Preferences prefs;
float axisR[3]={-1,0,0}, level[3]={}, acc[3]={};
bool calibrated=false;
float slope=0, velocity=0, ripple=0, rippleV=0;
int surface[240];

bool learnRight() {
  float v[3], proj=0, norm=0, len=0;
  for(int i=0;i<3;i++) { proj+=acc[i]*level[i]; norm+=level[i]*level[i]; }
  if(norm<0.5f) return false;
  for(int i=0;i<3;i++){
    v[i]=acc[i]-level[i]*proj/norm;
    len+=v[i]*v[i];
  }
  len=sqrtf(len);
  if(len<0.14f || len>0.8f) return false;
  for(int i=0;i<3;i++) axisR[i]=v[i]/len;
  return true;
}

void waterStep(float dt,float t) {
  float drive=0;
  for(int i=0;i<3;i++) drive+=(acc[i]-level[i])*axisR[i];
  float target=18*tanhf(WATER_GAIN*drive/18);
  // Use small integration steps to keep both waves stable as frame times vary.
  while(dt>0) {
    float h=fminf(dt,0.005f); dt-=h;
    velocity+=(105*(target-slope)-DAMPING*velocity)*h;
    slope+=velocity*h;
    rippleV+=(30*(target-slope)-340*ripple-4*rippleV)*h;
    ripple+=rippleV*h;
  }
  for(int x=0;x<240;x++) {
    float u=(x-119.5f)/119.5f;
    float y=25-slope*u+ripple*sinf(4.71239f*u)
            +1.15f*sinf(x*.055f+t*1.8f)+.65f*sinf(x*.117f-t*2.4f);
    surface[x]=lroundf(fmaxf(4,fminf(47,y)));
  }
}
void drawWater(float t) {
  for(int x=0;x<240;x++){
    int y=surface[x];
    canvas.drawFastVLine(x,0,y,TFT_BLACK);
    canvas.drawFastVLine(x,y+1,2,0x0352);
    canvas.drawFastVLine(x,y+3,3,0x0108);
    float light=sinf(x*.09f+t*2)+sinf(x*.17f-t);
    canvas.drawPixel(x,y,light>1?0xDFFF:0x36FF);
    if(light>1.35f) canvas.drawPixel(x,y+2,0x363F);
    if(light< -1.48f) canvas.drawPixel(x,y+7,0x0230);
  }
}

void sensorTask(void*) {
  Wire.begin(4,5,100000);
  Wire.setTimeOut(20);
  for (;;) {
    if(!wakeMPU()){Serial.println("Check MPU wiring"); delay(2000);continue;}
    float avg[3]={}, prevA[3]={}, packet[6]={};
    uint32_t start=millis(),lastHit=start,edge=start;
    int errors=0;
    bool first=true,pending=false;
    while(errors<5) {
      uint8_t raw[6];
      if(!readMPU(0x3B,raw,6)){errors++; delay(5);continue;}
      uint32_t now=millis();
      float sum=0;
      for(int i=0;i<3;i++){
        float a=(int16_t)((raw[2*i]<<8)|raw[2*i+1])/8192.0f;
        if(first) avg[i]=a;
        float d=(first||errors)?0:a-prevA[i];
        prevA[i]=a; sum+=d*d;
        avg[i]+=.15f*(a-avg[i]);
        packet[i]=avg[i];
        if(now-start<2000) packet[i+3]=avg[i];
      }
      first=false; errors=0;
      if(now-start>=2000) {
        xQueueOverwrite(motionQ,packet);
        // Detect abrupt changes between samples and reject sustained motion.
        float jump=sqrtf(sum);
        if(!pending && jump>TAP_G && now-lastHit>1200) {
          pending=true; edge=now;
        }
        if(pending && now-edge>=40){
          if(jump<TAP_G*.4f) xQueueSend(taps,&jump,0);
          pending=false; lastHit=now;
        }
      }
      delay(4);
    }
    Serial.println("MPU read error, retrying"); delay(500);
  }
}

struct Swimmer {
  float x,y,home,speed;
  int dir;
  uint16_t color;
  const char *right,*left;
};
Swimmer school[]={
  {95,51,51,23,1,0x07FF,"><((('>","<')))><"},
  {140,78,78,32,-1,0xFB37,"><((o>","<o))><"},
  {65,110,110,17,1,0xDFFF,"><( o>","<o )><"},
  {119,153,153,19,-1,0xFFE0,"><////o>","<o\\\\\\\\><"}
};
bool pellet[4]={}, fullFish[4]={};
float foodX[4]={56,102,146,188}, foodY[4];
bool feeding=false;

void feed() {
  if (feeding) return;
  feeding=true;
  for(int i=0;i<4;i++) {
    pellet[i]=true;
    fullFish[i]=false;
    foodY[i]=surface[(int)foodX[i]]+4;
  }
  Serial.println("FEED");
}

void labelAt(int x,int y,const char *s,uint16_t c,int size) {
  canvas.setTextSize(size);
  canvas.setTextColor(c);
  canvas.setCursor(x,y);
  canvas.print(s);
}
void tank(float t) {
  const int heights[]={54,35,58,41,31,46,60,39,55};
  for(int i=0;i<9;i++) {
    int x=12+27*i, y=239;
    for(int j=1;j<=6;j++) {
      int u=12+27*i+lroundf(j*1.1f*sinf(t*1.25f+i*.6f+j*.42f));
      int v=239-heights[i]*j/6;
      uint16_t c=(i%3==1)?0x0566:0x07EA;
      canvas.drawLine(x,y,u,v,c);
      if(j==2 || j==4) canvas.drawLine(u,v,u+(j==2?-6:6),v-8,c);
      x=u; y=v;
    }
  }
  int x=163+14*sinf(t*.47f), y=90+10*sinf(t*1.2f);
  labelAt(x,y,"  .---.",0xDA7F,1);
  labelAt(x,y+8," /     \\",0xDA7F,1);
  labelAt(x,y+16,"(_______)",0xDA7F,1);
  for(int j=0;j<2;j++)
    labelAt(x,y+24+8*j,sinf(t*4+j*3.14f)>0?" ) ( ) (":" ( ) ( )",0xB17F,1);
  x=91+74*sinf(t*.5f);
  labelAt(x,207,sinf(t*4)>0?"\\  o o  /":"V  o o  V",0xFC40,1);
  labelAt(x,215," (-----)",0xFC40,1);
  labelAt(x,223,sinf(t*7)>0?" /|   |\\":" \\|   |/",0xFC40,1);
}

void swim(float t,float dt) {
  bool claimed[4]={};
  for(int j=0;j<4;j++) {
    if(!pellet[j]) continue;
    foodY[j]+=(16+j)*dt;
    foodY[j]=fmaxf(foodY[j],surface[(int)foodX[j]]+4);
    if(foodY[j]>218) pellet[j]=false;
  }
  for(int i=0;i<4;i++) {
    Swimmer &f=school[i];
    int size=i==2?1:2;
    int w=strlen(f.right)*6*size;
    // Chase only the nearest unclaimed pellet ahead to avoid sudden turns.
    int target=-1;
    float nearest=NOTICE;
    if(!fullFish[i] && f.x>=0 && f.x<240) {
      for(int j=0;j<4;j++) {
        if(!pellet[j] || claimed[j] || foodY[j]<12) continue;
        float dx=foodX[j]-f.x, dy=foodY[j]-f.y;
        if(dx*f.dir < -BITE) continue;
        float d=hypotf(dx,dy);
        if(d<=nearest) { nearest=d; target=j; }
      }
    }
    if(target>=0) {
      claimed[target]=true;
      float dx=foodX[target]-f.x, dy=foodY[target]-f.y;
      float step=fminf(1.0f,dt*CHASE/fmaxf(nearest,0.01f));
      f.x+=step*dx; f.y+=step*dy;
      if(hypotf(foodX[target]-f.x,foodY[target]-f.y)<=BITE) {
        pellet[target]=false;
        fullFish[i]=true;
        canvas.drawCircle(roundf(f.x),roundf(f.y),4,0xFFFF);
      }
    } else {
      f.x+=f.dir*f.speed*CRUISE*dt;
      float diff=f.home+5*sinf(t*.8f+i)-f.y;
      f.y+=fmaxf(-12*dt,fminf(12*dt,diff));
      if(f.x>240+w) f.x=-1;
      if(f.x< -w) f.x=240;
    }
    int minY=0;
    for(int k=0;k<w;k++){
      int col=(int)f.x-f.dir*k;
      if(col>=0 && col<240 && surface[col]>minY) minY=surface[col];
    }
    f.y=fmaxf(f.y,minY+(i==2?15:11));
    int x=lroundf(f.x)-(f.dir>0?w-2:1), y=lroundf(f.y)-4*size;
    labelAt(x,y,f.dir>0?f.right:f.left,f.color,size);
    if(i==2) {
      int u=x+(f.dir>0?18:6);
      labelAt(u,y-8,"/\\",f.color,1);
      labelAt(u,y+8,"\\/",f.color,1);
    }
  }
  feeding=false;
  for(int j=0;j<4;j++) if(pellet[j]) {
    feeding=true;
    int x=lroundf(foodX[j]), y=lroundf(foodY[j]);
    canvas.fillCircle(x,y,2,0xFD20);
    canvas.drawPixel(x,y-1,0xFFFF);
  }
}

// Weather data from Open-Meteo https://open-meteo.com/ (CC BY 4.0)
static QueueHandle_t weatherQ;
static char body[2048];
static size_t usedBytes;

static bool readForecast(const char *json, char *line) {
  const char *cur=strstr(json,"\"current\"");
  if(!cur) return false;
  const char *a=strstr(cur,"\"temperature_2m\"");
  const char *b=strstr(cur,"\"weather_code\"");
  float temp;
  int code;
  if(!a || !b || sscanf(a,"\"temperature_2m\" : %f",&temp)!=1 ||
     sscanf(b,"\"weather_code\" : %d",&code)!=1 ||
     !isfinite(temp) || temp < -100 || temp > 70 || code<0 || code>99) return false;
  const char *desc=code<=1?"Clear":code<=3?"Cloud":code<=48?"Fog":
    (code>=71 && code<=77) || code==85 || code==86?"Snow":code>=95?"Storm":"Rain";
  snprintf(line,16,"%s %dC",desc,(int)lroundf(temp));
  return true;
}

static bool loadWeather(char *line) {
  esp_http_client_config_t cfg={};
  cfg.url=WEATHER_URL;
  cfg.timeout_ms=8000;
  cfg.crt_bundle_attach=esp_crt_bundle_attach;
  usedBytes=0;
  cfg.event_handler=[](esp_http_client_event_t *e)->esp_err_t {
    if(e->event_id==HTTP_EVENT_ON_DATA && e->data_len>0){
      if(usedBytes+e->data_len>=sizeof(body)){usedBytes=sizeof(body);return ESP_FAIL;}
      memcpy(body+usedBytes,e->data,e->data_len);
      usedBytes+=e->data_len;
    }
    return ESP_OK;
  };
  auto client=esp_http_client_init(&cfg);
  if(!client) return false;
  esp_err_t err=esp_http_client_perform(client);
  int status=esp_http_client_get_status_code(client);
  esp_http_client_cleanup(client);
  Serial.printf("Open-Meteo HTTP %d (%s)\n",status,esp_err_to_name(err));
  if(err!=ESP_OK || status!=200 || usedBytes>=sizeof(body)) return false;
  body[usedBytes]=0;
  return readForecast(body,line);
}

static void networkTask(void*) {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(TANK_SSID,TANK_PASS);
  bool online=false;
  uint32_t retry=millis(), due=0;
  char msg[16]="WiFi...";
  for(;;){
    if(WiFi.status()!=WL_CONNECTED){
      online=false;
      strcpy(msg,"WiFi...");
      if(millis()-retry>=30000){ WiFi.reconnect(); retry=millis(); }
    }else{
      if(!online){
        online=true;
        Serial.println("WiFi OK");
        configTime(8*3600,0,"ntp.aliyun.com","ntp.tencent.com","pool.ntp.org");
        due=millis();
      }
      if(time(nullptr)<1700000000) strcpy(msg,"Sync...");
      else if((int32_t)(millis()-due)>=0){
        bool ok=loadWeather(msg);
        if(!ok) strcpy(msg,"No data");
        due=millis()+(ok?900000UL:60000UL);
      }
    }
    xQueueOverwrite(weatherQ,msg);
    delay(1000);
  }
}

static void drawInfo(){
  static char msg[16]="WiFi...";
  if(weatherQ) xQueueReceive(weatherQ,msg,0);
  else strcpy(msg,"Net error");
  time_t now=time(nullptr);
  char clockText[6]="--:--";
  struct tm local={};
  if(now>=1700000000 && localtime_r(&now,&local))
    strftime(clockText,sizeof(clockText),"%H:%M",&local);
  labelAt(6,4,clockText,0xFFFF,2);
  labelAt(234-12*(int)strlen(msg),4,msg,0x9FFF,2);
}

void setup() {
  Serial.begin(115200);
  lcd.init();
  lcd.setRotation(VIEW);
  canvas.setColorDepth(16);
  canvas.setPsram(true);
  if(!canvas.createSprite(240,240)) {
    lcd.fillScreen(TFT_RED);
    Serial.println("Enable OPI PSRAM");
    while(true) delay(1000);
  }
  canvas.setTextWrap(false);
  canvas.setFont(&fonts::Font0);
  prefs.begin("wavefish",false);
  if(prefs.getBytesLength("right")==sizeof(axisR)) prefs.getBytes("right",axisR,sizeof(axisR));
  weatherQ=xQueueCreate(1,16);
  if(weatherQ && xTaskCreate(networkTask,"weather",12288,nullptr,1,nullptr)!=pdPASS){
    vQueueDelete(weatherQ);
    weatherQ=nullptr;
  }
  motionQ=xQueueCreate(1,6*sizeof(float));
  taps=xQueueCreate(1,sizeof(float));
  if(!motionQ || !taps || xTaskCreatePinnedToCore(sensorTask,"tap",4096,nullptr,2,nullptr,0)!=pdPASS)
    Serial.println("Sensor task failed");
}
void loop() {
  static uint32_t prev=millis();
  static float t=0;
  uint32_t now=millis();
  float dt=fminf((now-prev)*.001f,.10f);
  prev=now; t+=dt;
  float packet[6];
  static uint32_t lastSample=0;
  if(motionQ && xQueueReceive(motionQ,packet,0)==pdTRUE) {
    lastSample=now;
    for(int i=0;i<3;i++){ acc[i]=packet[i]; level[i]=packet[i+3]; }
    if(!calibrated) Serial.println("READY");
    calibrated=true;
  }
  if(now-lastSample>400) {
    calibrated=false;
    for(int i=0;i<3;i++) acc[i]=level[i];
  }
  waterStep(dt,t);
  float g;
  if(taps && xQueueReceive(taps,&g,0)==pdTRUE) {
    Serial.println("TAP"); feed();
  }
  while(Serial.available()){
    int key=Serial.read();
    if(key=='f') feed();
    if(key=='r'){
      if(calibrated && learnRight()){
        bool saved=prefs.putBytes("right",axisR,sizeof(axisR))==sizeof(axisR);
        Serial.println(saved?"RIGHT OK":"RIGHT RAM ONLY");
      } else Serial.println("Hold right side down 20 degrees and retry");
    }
  }
  canvas.fillSprite(TFT_BLACK);
  tank(t);
  swim(t,dt);
  drawWater(t);
  drawInfo();
  canvas.pushSprite(0,0);
  uint32_t elapsed=millis()-now;
  if(elapsed<33) delay(33-elapsed);
  else delay(1);
}
