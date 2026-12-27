#include "ui_screens.h"
#include "tft_config.h"
#include "project_config.h"
#include "third_party/qrcodegen.h"
#include <cstring>
#include <stdio.h>

namespace TftDisplay { extern Display tft; }
namespace TftDisplay {
static constexpr uint16_t BG=0x0841, PANEL=0x18E3, ACCENT=0x05FF, WHITE=0xFFFF, MUTED=0x9CF3, GREEN=0x07E0, RED=0xF800;

static void header(const char* title) {
  tft.fillScreen(BG); tft.fillRect(0,0,320,34,PANEL);
  tft.setTextColor(WHITE,BG); tft.setTextSize(2); tft.setCursor(10,9); tft.print(title);
}
static void button(int x,int y,int w,int h,const char* text,uint16_t color=ACCENT) {
  tft.fillRoundRect(x,y,w,h,8,color); tft.drawRoundRect(x,y,w,h,8,WHITE);
  tft.setTextColor(BG,color); tft.setTextSize(2);
  int16_t tw=tft.textWidth(text); tft.setCursor(x+(w-tw)/2,y+(h-16)/2); tft.print(text);
}
void drawSplash() {
  tft.fillScreen(BG); tft.fillRoundRect(56,45,208,130,18,PANEL);
  tft.setTextColor(ACCENT,BG); tft.setTextSize(4); tft.setCursor(105,72); tft.print("START");
  tft.setTextColor(WHITE,BG); tft.setTextSize(2); tft.setCursor(82,132); tft.print("Firmware Builder");
  tft.setTextSize(1); tft.setCursor(116,190); tft.print("CYD 320 x 240");
  tft.setCursor(125,207); tft.print("v" START_FIRMWARE_VERSION);
}
void drawConnecting(const char* ssid) {
  header("START / CONNECTING"); tft.setTextColor(WHITE,BG); tft.setTextSize(2);
  tft.setCursor(12,72); tft.print("Network:");
  tft.setCursor(12,102); tft.setTextColor(ACCENT,BG); tft.print(ssid?ssid:"");
  tft.drawRoundRect(20,160,280,16,7,MUTED);
  for(int i=0;i<4;i++){tft.fillCircle(130+i*20,205,5,ACCENT);}
}
static void drawQr(const char* ssid,const char* pass) {
  char payload[280];
  const char* fields[2]={ssid?ssid:"",pass?pass:""};
  char escaped[2][129]{};
  for(int f=0;f<2;f++) { size_t e=0; for(size_t i=0;fields[f][i] && e+2<sizeof(escaped[f]);i++) { char c=fields[f][i]; if(c=='\\'||c==';'||c==','||c=='"'||c==':') escaped[f][e++]='\\'; escaped[f][e++]=c; } escaped[f][e]=0; }
  if(pass && pass[0]) snprintf(payload,sizeof(payload),"WIFI:T:WPA;S:%s;P:%s;;",escaped[0],escaped[1]);
  else snprintf(payload,sizeof(payload),"WIFI:T:nopass;S:%s;;",escaped[0]);
  // Версия 13 покрывает максимально возможный Wi-Fi payload этого экрана.
  // Статические буферы не расходуют стек задачи отрисовки.
  static uint8_t tempBuffer[qrcodegen_BUFFER_LEN_FOR_VERSION(13)];
  static uint8_t qrBuffer[qrcodegen_BUFFER_LEN_FOR_VERSION(13)];
  if(!qrcodegen_encodeText(payload,tempBuffer,qrBuffer,qrcodegen_Ecc_MEDIUM,
      qrcodegen_VERSION_MIN,13,qrcodegen_Mask_AUTO,true)) return;
  const int modules=qrcodegen_getSize(qrBuffer);
  const int scale=2, size=modules*scale, ox=10, oy=47;
  tft.fillRect(ox-3,oy-3,size+6,size+6,WHITE);
  for(int y=0;y<modules;y++) for(int x=0;x<modules;x++)
    if(qrcodegen_getModule(qrBuffer,x,y)) tft.fillRect(ox+x*scale,oy+y*scale,scale,scale,BG);
}
void drawProvisionHome(const char* ssid,const char* pass,const char* ip) {
  header("WI-FI SETUP");
  drawQr(ssid,pass);
  tft.setTextSize(1); tft.setTextColor(WHITE,BG);
  tft.setCursor(10,202); tft.print("SSID: "); tft.print(ssid?ssid:"");
  tft.setCursor(10,216); tft.print("SECURITY: OPEN");
  tft.setCursor(10,230); tft.print("WEB: http://"); tft.print(ip?ip:"192.168.4.1");
  button(177,83,132,70,"SCAN WiFi",ACCENT);
  tft.setTextSize(1); tft.setTextColor(MUTED,BG); tft.setCursor(178,165); tft.print("AP stays online");
}
void drawRunning(const char* ssid,const char* ip) {
  header("START / RUNNING"); tft.setTextSize(2); tft.setTextColor(GREEN,BG);
  tft.setCursor(14,56); tft.print("CONNECTED");
  tft.setTextColor(WHITE,BG); tft.setCursor(14,100); tft.print("SSID:");
  tft.setCursor(14,126); tft.setTextColor(ACCENT,BG); tft.print(ssid?ssid:"");
  tft.setTextColor(WHITE,BG); tft.setCursor(14,169); tft.print("IP: ");
  tft.setTextColor(ACCENT,BG); tft.print(ip?ip:"");
  tft.setTextSize(1); tft.setTextColor(MUTED,BG); tft.setCursor(14,220); tft.print("Web OTA + ArduinoOTA");
  tft.fillRoundRect(275,4,40,26,6,ACCENT); tft.setTextColor(BG,ACCENT); tft.setCursor(284,12); tft.print("WiFi");
}
void drawScan(const char* title,const char* names[],const int rssi[],size_t count) {
  header(title?title:"SCAN WI-FI");
  for(size_t i=0;i<count && i<5;i++) {
    int y=42+31*static_cast<int>(i); tft.fillRoundRect(8,y,304,27,5,PANEL);
    tft.setTextSize(1); tft.setTextColor(WHITE,PANEL); tft.setCursor(16,y+9);
    tft.print(names[i]); tft.setCursor(264,y+9); tft.printf("%d",rssi[i]);
  }
  button(8,207,142,27,"RESCAN",ACCENT); button(168,207,144,27,"BACK (QR)",MUTED);
}
void drawKeyboard(const char* ssid,const char* pass,bool show,uint8_t layout) {
  header("WI-FI PASSWORD");
  tft.setTextSize(1); tft.setTextColor(WHITE,BG); tft.setCursor(8,40); tft.print(ssid?ssid:"");
  tft.fillRoundRect(8,54,304,28,5,PANEL); tft.setTextSize(2); tft.setCursor(14,60);
  if(show) tft.print(pass); else for(size_t i=0;pass && pass[i];i++) tft.print('*');
  button(258,55,52,26,show?"HIDE":"SHOW",MUTED);
  const char* rows[3][3]={
    {"qwertyuiop","asdfghjkl","zxcvbnm"},
    {"QWERTYUIOP","ASDFGHJKL","ZXCVBNM"},
    {"1234567890","@#$%&-*+!?","./:;()_"}
  };
  for(int r=0;r<3;r++) {
    int len=strlen(rows[layout][r]), y=91+r*31, keyW=300/len;
    for(int c=0;c<len;c++) {
      int x=10+c*keyW; tft.fillRoundRect(x,y,keyW-2,27,4,PANEL);
      tft.setTextSize(1); tft.setTextColor(WHITE,PANEL); tft.setCursor(x+(keyW-2)/2-3,y+10); tft.print(rows[layout][r][c]);
    }
  }
  button(8,190,62,42,"BACK",MUTED); button(78,190,62,42,"DEL",RED);
  button(148,190,62,42,"abc",PANEL); button(218,190,94,42,"CONNECT",GREEN);
}
} // namespace TftDisplay
