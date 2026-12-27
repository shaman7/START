#include "ui_wifi_kb.h"
#include "tft_config.h"
#include <cstring>
namespace TftDisplay { extern Display tft; }
namespace TftDisplay {
bool buildWifiQrPayload(const char* ssid,const char* password,char* out,size_t cap) {
  if(!ssid||!password||!out||cap<8) return false;
  size_t pos=0;
  auto add=[&](const char* s)->bool { for(;*s;s++){ if(*s=='\\'||*s==';'||*s==','||*s=='"'||*s==':'){if(pos+1>=cap)return false;out[pos++]='\\';} if(pos+1>=cap)return false;out[pos++]=*s;} return true; };
  const char* prefix="WIFI:T:WPA;S:"; const char* middle=";P:"; const char* suffix=";;";
  if(!add(prefix)||!add(ssid)||!add(middle)||!add(password)||!add(suffix)) return false;
  out[pos]=0; return true;
}
bool touchPressed(uint16_t& x,uint16_t& y) { return tft.getTouch(&x,&y); }
}
