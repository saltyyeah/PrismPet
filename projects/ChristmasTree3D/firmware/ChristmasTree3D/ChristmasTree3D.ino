// ChristmasTree3D | ESP32S3 Dev Module | 16MB Flash | OPI PSRAM | LovyanGFX
// ST7789 SCL 12, SI 11, CS 10, DC 9, RST 8, VCC/BL 3V3, GND common
// GY-521 SDA 4, SCL 5. Send t at 115200 baud to trigger without a tap.
#define LGFX_USE_V1
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <Wire.h>
#include <math.h>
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

// Discard failed reads to avoid false triggers.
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

void sensorTask(void*) {
  Wire.begin(4,5,100000);
  Wire.setTimeOut(20);
  for (;;) {
    if(!wakeMPU()){Serial.println("Check MPU wiring"); delay(2000);continue;}
    float prevA[3]={};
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
        float d=(first||errors)?0:a-prevA[i];
        prevA[i]=a; sum+=d*d;
      }
      first=false; errors=0;
      if(now-start>=2000) {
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

namespace Noel {
constexpr int needles=1500, ribbon=360, bulbs=64, count=needles+ribbon+bulbs;
constexpr float tau=6.283185307f;
struct Point {
  float x,y,z,dx,dy,dz;
  uint8_t shade;
};
Point tree[count];
struct Flake {float x,y,speed;};
Flake snow[82];
float angle=0, clockSec=0, age=4;
float unit(){return random(10000)*.0001f;}
uint16_t rgb(int r,int g,int b){
  return uint16_t(((r&248)<<8)|((g&252)<<3)|(b>>3));
}
// Five overlapping tiers, with the light string following the outer silhouette.
float radius(float h){
  float scallop=fmodf(h*5,1.0f);
  return 3+78*h*(.76f+.24f*scallop);
}
void seedScene(){
  for(int i=0;i<count;i++){
    Point &p=tree[i];
    float h=sqrtf(unit()), a=tau*unit();
    if(i>=needles && i<needles+ribbon){
      h=.075f+.91f*(i-needles)/ribbon;
      a=tau*4.6f*h;
    }
    float r=radius(h)*(i<needles ? .32f+.68f*sqrtf(unit()):1.025f);
    p.x=r*cosf(a); p.z=r*sinf(a); p.y=-83+155*h;
    float dir=tau*unit(), dist=30+115*unit();
    p.dx=dist*cosf(dir); p.dy=dist*sinf(dir); p.dz=130*unit()-65;
    p.shade=random(256);
  }
  for(auto &f:snow) f={240*unit(),240*unit(),10+32*unit()};
}
float smooth(float u){
  u=fminf(1,fmaxf(0,u));return u*u*(3-2*u);
}
void star(float size){
  float ax=120,ay=23-size;
  for(int j=1;j<=10;j++){
    float r=(j%2?.44f:1)*size,a=j*tau/10;
    float bx=120+r*sinf(a),by=23-r*cosf(a);
    canvas.fillTriangle(120,23,ax,ay,bx,by,j%2?0xffec:0xfd20);
    ax=bx;ay=by;
  }
  canvas.fillCircle(120,23,2,0xffff);
}
void frame(float dt){
  clockSec=fmodf(clockSec+dt, tau*50);
  angle=fmodf(angle+dt*.55f,tau);
  age=fminf(4,age+dt);
  float burst=(1-powf(1-fminf(1,age/.78f),3))*(1-smooth((age-1.02f)/1.95f));
  float c=cosf(angle),s=sinf(angle);
  canvas.fillSprite(0x0022);
  for(int j=0;j<3;j++)
    canvas.drawEllipse(120,208,94-j*9,19-j*3,rgb(7,33+j*13,48+j*12));
  for(auto &f:snow){
    f.y+=dt*f.speed;
    if(f.y>=240){f.y-=240;f.x=240*unit();}
    int x=int(f.x+5*sinf(clockSec+f.speed)+240)%240;
    if(f.speed>36) canvas.fillCircle(x,f.y,1,0xc71e);
    else canvas.drawPixel(x,f.y,f.speed>22?0x8454:0x4a8a);
  }
  // Rotate about the vertical axis, then project far and near halves in order.
  const uint16_t colors[]={0xfa29,0xff66,0x67ff,0xfc3a,0xffff,0xfba3};
  for(int pass=0;pass<2;pass++){
    for(int i=0;i<count;i++){
      const Point &p=tree[i];
      float z=p.x*s+p.z*c+p.dz*burst;
      if((z>=0)!=bool(pass))continue;
      float k=370/(370-z);
      int x=120+(p.x*c-p.z*s+p.dx*burst)*k;
      int y=120+(p.y+p.dy*burst+z*.08f)*k;
      if(x<0||x>=240||y<0||y>=240)continue;
      int v=(pass?105:42)+p.shade/(pass?2:4);
      if(i<needles){
        auto ink=rgb(v/7+int(115*burst),v,v*3/5);
        if(pass && p.shade>152) canvas.fillCircle(x,y,1,ink);
        else canvas.drawPixel(x,y,ink);
      }else if(i<needles+ribbon){
        canvas.fillCircle(x,y,1,pass?0xfe46:0x9261);
        if(pass && i%4==0) canvas.drawPixel(x,y,0xfffa);
      }else{
        auto ink=colors[i%6];
        float lit=sinf(3*clockSec+p.shade);
        if(pass && lit>.72f){
          canvas.drawFastHLine(x-4,y,9,ink);
          canvas.drawFastVLine(x,y-4,9,ink);
        }
        canvas.fillCircle(x,y,pass?2:1,ink);
        if(lit>0)canvas.drawPixel(x,y,0xffff);
      }
    }
  }
  star((12+1.4f*sinf(3*clockSec))*(1-.72f*burst));
  canvas.pushSprite(0,0);
}
}
uint32_t previousFrame;
void setup(){
  Serial.begin(115200);
  lcd.init();
  lcd.setRotation(VIEW);
  canvas.setColorDepth(16);
  canvas.setPsram(true);
  if(!canvas.createSprite(240,240)){
    canvas.setPsram(false);
    canvas.setColorDepth(8);
    if(!canvas.createSprite(240,240)){
      lcd.fillScreen(TFT_RED);
      while(true){Serial.println("Enable OPI PSRAM");delay(2000);}
    }
  }
  Noel::seedScene();
  taps=xQueueCreate(1,sizeof(float));
  if(!taps || xTaskCreate(sensorTask,"tap",4096,nullptr,2,nullptr)!=pdPASS)
    Serial.println("Tap sensor unavailable. Send t.");
  previousFrame=millis();
}
void loop(){
  uint32_t now=millis(),elapsed=now-previousFrame;
  if(elapsed<33){delay(1);return;}
  previousFrame=now;
  float hit;
  bool trigger=taps && xQueueReceive(taps,&hit,0)==pdTRUE;
  while(Serial.available()>0){
    int key=Serial.read();
    if(key=='t'||key=='T')trigger=true;
  }
  if(trigger && Noel::age>=3) Noel::age=0;
  Noel::frame(fminf(.1f,elapsed*.001f));
}
