#include "tft_module.h"
#include "tft_config.h"
#include "ui_screens.h"
#include "ui_wifi_kb.h"
#include "start_events.h"
#include "start_wifi_service.h"
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <cstring>

namespace TftDisplay {
Display tft;
struct Message { uint8_t type; char ssid[33]; char password[64]; char ip[20]; uint8_t value; uint8_t second; };
static QueueHandle_t queue=nullptr;
static char apSsid[33]="START-SETUP", apPassword[64]="", apIp[20]="192.168.4.1";
static char selectedSsid[33]="", password[64]="";
static char netNames[5][33]; static int netRssi[5]; static size_t netCount=0;
static bool showPassword=false, touchWasDown=false, moduleOwnsScan=false; static uint8_t layout=0;
static Screen screen=Screen::SPLASH;
static uint32_t lastTouch=0;

static void enqueue(uint8_t type,const StartEvents::Event& e) {
  if(!queue) return; Message m{}; m.type=type;
  if(e.ssid) strlcpy(m.ssid,e.ssid,sizeof(m.ssid));
  if(e.password) strlcpy(m.password,e.password,sizeof(m.password));
  if(e.ip) strlcpy(m.ip,e.ip,sizeof(m.ip));
  xQueueSend(queue,&m,0);
}
static void onBoot(void*,const StartEvents::Event& e){enqueue(1,e);}
static void onConnecting(void*,const StartEvents::Event& e){enqueue(e.state==StartEvents::State::AP_STA_CONNECTING?6:2,e);}
static void onAp(void*,const StartEvents::Event& e){enqueue(3,e);}
static void onConnected(void*,const StartEvents::Event& e){enqueue(4,e);}
static void onDisconnected(void*,const StartEvents::Event& e){enqueue(5,e);}
static void onState(void*,const StartEvents::Event& e){ if(e.state==StartEvents::State::AP_STA_CONNECTING) enqueue(6,e); }

static void startScan() {
  int state=WiFi.scanComplete();
  if(state==WIFI_SCAN_RUNNING) { moduleOwnsScan=false; screen=Screen::SCAN; drawScan("CORE SCAN BUSY",nullptr,nullptr,0); return; }
  WiFi.scanDelete();
  const int started=WiFi.scanNetworks(true,true);
  moduleOwnsScan=(started==WIFI_SCAN_RUNNING || started>=0);
  screen=Screen::SCAN; drawScan(moduleOwnsScan?"SCANNING...":"SCAN BUSY",nullptr,nullptr,0);
}
static void finishScan() {
  int n=WiFi.scanComplete(); if(n==WIFI_SCAN_RUNNING) return;
  netCount=0;
  if(n>0) {
    for(int i=0;i<n;i++) {
      String s=WiFi.SSID(i); if(!s.length()) continue;
      int pos=static_cast<int>(netCount);
      if(netCount<5) netCount++;
      else { pos=4; if(WiFi.RSSI(i)<=netRssi[4]) continue; }
      while(pos>0 && WiFi.RSSI(i)>netRssi[pos-1]) {
        if(pos<5){strlcpy(netNames[pos],netNames[pos-1],33);netRssi[pos]=netRssi[pos-1];} pos--;
      }
      strlcpy(netNames[pos],s.c_str(),33); netRssi[pos]=WiFi.RSSI(i);
    }
  }
  WiFi.scanDelete();
  const char* names[5]; for(size_t i=0;i<netCount;i++) names[i]=netNames[i];
  drawScan("SELECT NETWORK",names,netRssi,netCount);
}
static void handleTouch(uint16_t x,uint16_t y) {
  if(millis()-lastTouch<220) return; lastTouch=millis();
  if(screen==Screen::PROVISION_HOME) { if(x>160 && y>65 && y<185) startScan(); }
  else if(screen==Screen::SCAN) {
    if(y>200 && x<155){startScan();return;}
    if(y>200 && x>=155){screen=Screen::PROVISION_HOME;drawProvisionHome(apSsid,apPassword,apIp);return;}
    int idx=(static_cast<int>(y)-42)/31;
    if(idx>=0 && idx<static_cast<int>(netCount)) {
      strlcpy(selectedSsid,netNames[idx],sizeof(selectedSsid)); password[0]=0; showPassword=false; layout=0;
      screen=Screen::KEYBOARD; drawKeyboard(selectedSsid,password,showPassword,layout);
    }
  } else if(screen==Screen::KEYBOARD) {
    if(y>=190) {
      if(x<72){screen=Screen::SCAN; const char* names[5];for(size_t i=0;i<netCount;i++)names[i]=netNames[i];drawScan("SELECT NETWORK",names,netRssi,netCount);}
      else if(x<145){size_t n=strlen(password);if(n)password[n-1]=0;drawKeyboard(selectedSsid,password,showPassword,layout);}
      else if(x<215){layout=(layout+1)%3;drawKeyboard(selectedSsid,password,showPassword,layout);}
      else {if(startWifiSaveAndConnect(selectedSsid,password)){screen=Screen::CONNECTING;drawConnecting(selectedSsid);}else {tft.fillRect(0,170,320,18,0xF800);}}
      return;
    }
    if(y>=55 && y<86 && x>250){showPassword=!showPassword;drawKeyboard(selectedSsid,password,showPassword,layout);return;}
    if(y>=91 && y<184) {
      int row=(y-91)/31; const char* rows[3][3]={{"qwertyuiop","asdfghjkl","zxcvbnm"},{"QWERTYUIOP","ASDFGHJKL","ZXCVBNM"},{"1234567890","@#$%&-*+!?","./:;()_"}};
      int len=strlen(rows[layout][row]), kw=300/len, col=(x-10)/kw;
      if(x>=10 && col>=0 && col<len){size_t n=strlen(password);if(n<63){password[n]=rows[layout][row][col];password[n+1]=0;}drawKeyboard(selectedSsid,password,showPassword,layout);}
    }
  } else if(screen==Screen::RUNNING && x>270 && y<42) {
    startWifiStartAp();
  }
}
static void task(void*) {
  ledcSetup(7, 5000, 8);
  ledcAttachPin(21, 7);
  ledcWrite(7, 255);
  pinMode(36,INPUT);
  tft.init(); tft.setRotation(1); drawSplash(); vTaskDelay(pdMS_TO_TICKS(1300));
  screen=Screen::CONNECTING; drawConnecting("Starting...");
  Message m{};
  for(;;) {
    if(xQueueReceive(queue,&m,pdMS_TO_TICKS(20))==pdTRUE) {
      if(m.type==1){drawSplash();}
      else if(m.type==7){ ledcWrite(7, m.value); tft.setRotation(m.second & 0x03); drawSplash(); }
      else if(m.type==2){screen=Screen::CONNECTING;drawConnecting(m.ssid);}
      else if(m.type==6){if(screen==Screen::PROVISION_HOME){tft.fillRect(177,8,135,18,0x18E3);tft.setTextSize(1);tft.setTextColor(0x05FF,0x18E3);tft.setCursor(181,13);tft.print("STA CONNECTING");}else {screen=Screen::CONNECTING;drawConnecting(m.ssid);}}
      else if(m.type==3){strlcpy(apSsid,m.ssid,sizeof(apSsid));strlcpy(apPassword,m.password,sizeof(apPassword));strlcpy(apIp,m.ip,sizeof(apIp));screen=Screen::PROVISION_HOME;drawProvisionHome(apSsid,apPassword,apIp);}
      else if(m.type==4){screen=Screen::RUNNING;drawRunning(m.ssid,m.ip);}
      else if(m.type==5){if(screen==Screen::RUNNING){tft.fillRoundRect(170,40,140,24,5,0xF800);tft.setTextSize(1);tft.setTextColor(0xFFFF,0xF800);tft.setCursor(180,48);tft.print("WiFi disconnected");}else {screen=Screen::CONNECTING;drawConnecting("Connection lost");}}
    }
    if(screen==Screen::SCAN && moduleOwnsScan && WiFi.scanComplete()!=WIFI_SCAN_RUNNING) { finishScan(); moduleOwnsScan=false; }
    uint16_t x=0,y=0; bool down=touchPressed(x,y);
    if(down && !touchWasDown) handleTouch(x,y);
    touchWasDown=down;
    vTaskDelay(pdMS_TO_TICKS(25));
  }
}
}
bool tftModuleSetSettings(uint8_t brightness, uint8_t rotation) {
  using namespace TftDisplay;
  if (!queue) return false;
  Message m{}; m.type = 7; m.value = brightness; m.second = rotation;
  return xQueueSend(queue, &m, 0) == pdTRUE;
}
bool tftModuleRegister() {
  using namespace TftDisplay;
  queue=xQueueCreate(8,sizeof(Message)); if(!queue) return false;
  static int context=0;
  StartEvents::Subscriber s{}; s.context=&context;
  s.onBoot=onBoot;s.onConnecting=onConnecting;s.onApStarted=onAp;s.onConnected=onConnected;
  s.onDisconnected=onDisconnected;s.onStateChanged=onState;
  if(!StartEvents::subscribe(s)) return false;
  return xTaskCreatePinnedToCore(task,"start-tft",8192,nullptr,1,nullptr,1)==pdPASS;
}
