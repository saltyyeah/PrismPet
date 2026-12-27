// PulsePause | ESP32-S3 + ST7789 240x240 + MAX30102 (SDA 4, SCL 5)
// Arduino IDE: ESP32S3 Dev Module, OPI PSRAM, LovyanGFX
#define LGFX_USE_V1
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <Wire.h>
#include <MAX30105.h>
#include <heartRate.h>
#include <math.h>
#include <spo2_algorithm.h>
// SparkFun MAX3010x Pulse and Proximity Sensor Library 1.1.2
constexpr int VIEW = 7; // Direct view 3, mirrored prism 7
constexpr long CONTACT_IR = 50000; // Fingertip, tune for your sensor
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

MAX30105 sensor;
constexpr uint16_t BG=0x0863, WHITE_INK=0xF7DF, MINT=0x4F79,
                   ROSE=0xFAAC, DIM=0x8CD6, GRID=0x19A6;
constexpr int N=110;
float wave[N]={}, baseline=0, smooth=0, scaleY=100;
int head=0, points=0;
float rates[5]={}, average=0;
int used=0, slot=0, shown=0;
uint32_t ticks=0, lastPeak=0, accepted=0, contactStart=0;
uint32_t lastReport=0, lastFrame=0, received=0;
long ir=0;
bool contact=false, online=false;

// Tap the base once to start a new session or pause. Serial 1/0 also works at 115200.
constexpr float TAP_G = 0.18f; // Smaller = more sensitive
uint8_t MPU=0x68;
bool motionOK=false, running=false;
uint32_t changedAt=0;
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


float peakG=0;
uint32_t peakAt=0, retryAt=0, statusAt=0;
uint8_t readErrors=0;
bool connectMotion() {
  for(int addr=0x68;addr<=0x69;addr++) {
    MPU=addr;
    if(wakeMPU()) { readErrors=0; return true; }
  }
  return false;
}

bool tapped() {
  static uint32_t polled=0, edge=0, quietAt=0;
  static float prev[3]={};
  static bool first=true, pending=false, armed=false;
  uint32_t t=millis();
  if(!motionOK || t-polled<5) return false;
  polled=t;
  uint8_t raw[6];
  if(!readMPU(0x3B,raw,6)) {
    if(++readErrors>=4) motionOK=false;
    first=true; armed=pending=false; quietAt=t; return false;
  }
  readErrors=0;
  float sum=0;
  for(int i=0;i<3;i++) {
    float a=(int16_t)((raw[2*i]<<8)|raw[2*i+1])/8192.0f;
    float d=a-prev[i]; prev[i]=a; sum+=d*d;
  }
  float jump=sqrtf(sum);
  if(first || t-changedAt<1200) {
    first=false; pending=armed=false; quietAt=t; return false;
  }
  if(t-peakAt>1600 || jump>peakG) { peakG=jump; peakAt=t; }
  if(jump>TAP_G*0.4f) quietAt=t;
  if(!armed && t-quietAt>=150) armed=true;
  if(armed && !pending && jump>TAP_G) { pending=true; edge=t; }
  if(pending && t-edge>=45 && t-quietAt>=25) {
    pending=armed=false;
    return t-edge<=160;
  }
  if(pending && t-edge>160) pending=armed=false;
  return false;
}

// Four seconds of paired red/IR samples at 25 Hz, updated once per second.
// Estimates only. No clinical calibration or diagnostic use.
uint32_t irBuf[100], redBuf[100], sumIR=0, sumRed=0;
int pairs=0, partialCount=0, oxygen=-1;
// One heart-rate observation per valid second and one SpO2 observation
// per valid algorithm result. Contact loss does not erase this session.
bool paused=false;
uint32_t sessionStart=0, elapsedSec=0, hrCount=0, oxCount=0;
double hrTotal=0, oxTotal=0;
void sessionChange(bool start, uint32_t now) {
  if(start) {
    paused=false;
    sessionStart=now;
    elapsedSec=hrCount=oxCount=0;
    hrTotal=oxTotal=0;
  } else if(running) {
    elapsedSec=(now-sessionStart)/1000;
    paused=true;
  }
}
void recordHeart() {
  if(running && online && contact && used==5 && accepted && ticks-accepted<=150) {
    hrTotal+=average;
    ++hrCount;
  }
}
void clearOxygen() {
  pairs=partialCount=0;
  sumIR=sumRed=0;
  oxygen=-1;
}
void addOxygen(uint32_t infrared, uint32_t red) {
  if(!red || infrared>=262140 || red>=262140) { clearOxygen(); return; }
  sumIR+=infrared; sumRed+=red;
  if(++partialCount<4) return;
  irBuf[pairs]=sumIR/4;
  redBuf[pairs]=sumRed/4;
  sumIR=sumRed=0; partialCount=0;
  if(++pairs<100) return;
  int32_t sp=-1, hr=-1;
  int8_t validSp=0, validHr=0;
  maxim_heart_rate_and_oxygen_saturation(irBuf,100,redBuf,&sp,&validSp,&hr,&validHr);
  oxygen=(validSp && validHr && sp>0 && sp<=100 && hr>=40 && hr<=180 &&
          used>=2 && fabsf(average-hr)<=15) ? sp : -1;
  if(running && oxygen>0) { oxTotal+=oxygen; ++oxCount; }
  memmove(irBuf,irBuf+25,75*sizeof(uint32_t));
  memmove(redBuf,redBuf+25,75*sizeof(uint32_t));
  pairs=75;
}

void clearRates() {
  clearOxygen();
  used=slot=shown=0;
  average=0;
  lastPeak=accepted=0;
}

void resetContact() {
  contact=false;
  clearRates();
  points=head=0;
  smooth=0;
  scaleY=100;
}

// 400 samples/s averaged in groups of 4 = one FIFO sample per 10 ms.
// Count samples so that SPI transfers do not alter the beat interval.
void samplePulse(long value, uint32_t red) {
  ++ticks;
  ir=value;
  bool peak=checkForBeat(value);
  if (value < (contact ? CONTACT_IR-5000 : CONTACT_IR)) {
    if(contact) resetContact();
    return;
  }
  if(!contact) {
    contact=true;
    contactStart=ticks;
    baseline=value;
  }
  if(ticks-contactStart>=100) addOxygen(value,red);
  baseline+=0.035f*(value-baseline);
  smooth+=0.24f*(value-baseline-smooth);
  if((ticks & 3)==0) {
    wave[head]=smooth;
    head=(head+1)%N;
    if(points<N) ++points;
    scaleY=fmaxf(80, fmaxf(fabsf(smooth),scaleY*0.98f));
  }
  if(lastPeak && ticks-lastPeak>200) clearRates();
  if(!peak || ticks-contactStart<100) return;
  if(!lastPeak) { lastPeak=ticks; return; }
  uint32_t gap=ticks-lastPeak;
  if(gap<34) return;
  lastPeak=ticks;
  if(gap>150) { clearRates(); lastPeak=ticks; return; }
  rates[slot]=6000.0f/gap;
  slot=(slot+1)%5;
  if(used<5) ++used;
  float sum=0;
  for(int i=0;i<used;i++) sum+=rates[i];
  average=sum/used;
  accepted=ticks;
}

void renderPulse() {
  canvas.fillScreen(BG);
  canvas.setTextSize(2);
  if(paused) {
    canvas.setTextColor(MINT);
    canvas.setCursor(12,12); canvas.print("PAUSED");
    canvas.setTextSize(1);
    canvas.setCursor(143,17);
    canvas.printf("%02lu:%02lu:%02lu",(unsigned long)(elapsedSec/3600),
                  (unsigned long)(elapsedSec/60%60),(unsigned long)(elapsedSec%60));
    canvas.drawFastHLine(12,39,216,GRID);
    canvas.setTextColor(DIM);
    canvas.setTextSize(2);
    canvas.setCursor(12,55); canvas.print("Avg BPM");
    canvas.setCursor(12,122); canvas.print("Avg O2%");
    canvas.setTextColor(WHITE_INK);
    canvas.setTextSize(4);
    canvas.setCursor(112,51);
    if(hrCount) canvas.printf("%.1f",hrTotal/hrCount);
    else canvas.print("--");
    canvas.setTextColor(0x66FF);
    canvas.setCursor(112,118);
    if(oxCount) canvas.printf("%.1f",oxTotal/oxCount);
    else canvas.print("--");
    canvas.setTextSize(1); canvas.setTextColor(DIM);
    canvas.setCursor(12,89); canvas.printf("Valid readings: %lu",(unsigned long)hrCount);
    canvas.setCursor(12,156); canvas.printf("Valid readings: %lu",(unsigned long)oxCount);
    canvas.drawFastHLine(12,182,216,GRID);
    canvas.setTextSize(2); canvas.setTextColor(MINT);
    canvas.setCursor(12,202); canvas.print(motionOK?"Tap: new session":"MPU retry / USB 1");
    canvas.pushSprite(0,0);
    return;
  }
  if(!running) {
    canvas.setTextColor(MINT);
    canvas.setCursor(78,24); canvas.print("STANDBY");
    canvas.setCursor(42,64);
    if(motionOK) canvas.printf("MPU 0x%02X OK", MPU);
    else { canvas.setTextColor(ROSE); canvas.print("MPU RETRY"); }
    canvas.setTextColor(WHITE_INK);
    canvas.setCursor(36,104);
    if(motionOK) canvas.printf("Peak  %.2f g",peakG);
    else canvas.print("SDA 4  SCL 5");
    canvas.setCursor(36,136); canvas.printf("Limit %.2f g",TAP_G);
    canvas.setTextColor(MINT);
    canvas.setCursor(48,184);
    if(!motionOK) canvas.print("Retrying...");
    else if(millis()-changedAt<1400) canvas.print("Hold still");
    else canvas.print("Tap to start");
    canvas.setTextSize(1); canvas.setTextColor(DIM);
    canvas.setCursor(72,216); canvas.print("MAX30102 0x57 OK");
    canvas.pushSprite(0,0);
    return;
  }
  canvas.setTextColor(MINT);
  canvas.setCursor(16,14); canvas.print("BPM");
  canvas.setCursor(144,14); canvas.print("SpO2 %");
  bool flash=accepted && ticks-accepted<15;
  int r=flash?7:5;
  uint16_t ink=flash?ROSE:0xA20A;
  canvas.fillCircle(83-r,18,r,ink);
  canvas.fillCircle(83+r,18,r,ink);
  canvas.fillTriangle(83-2*r,18,83+2*r,18,83,18+2*r+1,ink);
  canvas.drawFastVLine(119,12,80,GRID);
  canvas.setTextColor(WHITE_INK);
  canvas.setTextSize(5);
  canvas.setCursor(shown>=100?15:30,46);
  if(shown) canvas.print(shown); else canvas.print("--");
  canvas.setTextColor(0x66FF);
  canvas.setCursor(oxygen>=100?135:150,46);
  if(oxygen>0) canvas.print(oxygen); else canvas.print("--");
  canvas.setTextSize(1);
  canvas.setTextColor(DIM);
  canvas.setCursor(12,110); canvas.printf("IR %ld",ir);
  canvas.setCursor(151,110); canvas.print(motionOK?"TAP TO PAUSE":"USB 0 PAUSE");
  for(int y=132;y<=196;y+=16) canvas.drawFastHLine(10,y,220,GRID);
  for(int x=10;x<=230;x+=22) canvas.drawFastVLine(x,132,65,GRID);
  int prev=164;
  for(int i=0;i<points;i++) {
    int x=228-2*(points-1-i);
    int y=164+(int)constrain(wave[(head+N-points+i)%N]*30/scaleY,-31.f,31.f);
    if(i) {
      canvas.drawLine(x-2,prev,x,y,ROSE);
      canvas.drawLine(x-2,prev+1,x,y+1,ROSE);
    }
    prev=y;
  }
  const char* state=!online?"Check sensor":!contact?"Place your finger":
                     !shown?"Hold still":oxygen<0?"Checking SpO2":"Monitoring";
  canvas.setTextSize(2);
  canvas.setTextColor(shown?MINT:WHITE_INK);
  canvas.setCursor(120-6*(int)strlen(state),211);
  canvas.print(state);
  canvas.pushSprite(0,0);
}

void monitorPower(bool start) {
  sessionChange(start,millis());
  running=start;
  if(start) { sensor.wakeUp(); sensor.clearFIFO(); }
  else sensor.shutDown();
  while(sensor.available()) sensor.nextSample();
  resetContact();
  ir=0; ticks=0; online=start;
  changedAt=received=lastReport=millis();
  Serial.println(start?"START":paused?"PAUSED":"READY");
  renderPulse();
}

void setup() {
  Serial.begin(115200);
  lcd.init();
  lcd.setRotation(VIEW);
  lcd.fillScreen(BG);
  canvas.setColorDepth(16);
  if(!canvas.createSprite(240,240)) {
    lcd.setTextColor(WHITE_INK);
    lcd.print("Display buffer error");
    while(true) delay(1000);
  }
  lcd.setTextSize(2);
  lcd.setTextColor(MINT);
  lcd.setCursor(32,104); lcd.print("Starting...");
  delay(1000);
  Wire.begin(4,5,100000);
  Wire.setTimeOut(30);
  while(!sensor.begin(Wire,I2C_SPEED_STANDARD)) {
    lcd.fillScreen(BG);
    lcd.setCursor(24,84); lcd.print("MAX30102 RETRY");
    lcd.setCursor(24,124); lcd.print("SDA 4  SCL 5");
    delay(1000);
  }
  sensor.setup(0x1F,4,2,400,411,4096);
  motionOK=connectMotion();
  retryAt=millis();
  monitorPower(false);
}

void loop() {
  while(Serial.available()>0) {
    int cmd=Serial.read();
    if(cmd=='1' && !running) monitorPower(true);
    if(cmd=='0' && running) monitorPower(false);
  }
  if(running && !motionOK && readErrors>=4) { readErrors=0; monitorPower(false); }
  if(tapped()) { peakG=0; monitorPower(!running); }
  if(!running) {
    if(!motionOK && millis()-retryAt>=1000) {
      motionOK=connectMotion();
      retryAt=millis();
      if(motionOK) changedAt=retryAt;
    }
    if(millis()-statusAt>=250) { renderPulse(); statusAt=millis(); }
    delay(1); return;
  }
  sensor.check();
  while(sensor.available()) {
    uint32_t infrared=sensor.getFIFOIR(), red=sensor.getFIFORed();
    sensor.nextSample();
    samplePulse(infrared,red);
    received=millis();
    online=true;
  }
  uint32_t now=millis();
  if(now-received>500) {
    online=false; ir=0; resetContact();
  }
  if(now-lastReport>=1000) {
    lastReport=now;
    recordHeart();
    shown=used==5?(int)roundf(average):0;
    Serial.printf("IR: %ld  AVG: %.1f  SpO2: ",ir,average);
    if(oxygen>0) Serial.printf("%d%%\n",oxygen);
    else Serial.println("--");
  }
  if(now-lastFrame>=40) {
    lastFrame=now;
    renderPulse();
  } else delay(1);
}
