#include <Arduino.h>
#include "song_data.h"
#include <stdint.h>
#include <string.h>

// ChainVGM4 R21: independent 2x SN76489 + 2x AY8910/YM2149 register banks.
// Each chip owns three tone and one percussion approximation lanes.
// Physical bus size is DISCOVERED. Maximum 16 is a software array bound,
// NOT a power or real-time performance guarantee.
static constexpr uint8_t MAX_BUZZERS=16,MAX_SN=2,MAX_AY=2;
static constexpr uint16_t NOISE_HZ=440;
static constexpr uint8_t NOISE_DUTY=20, TONE_DUTY=40;
static constexpr uint32_t NOISE_MS=25;
static constexpr int BUTTON_PIN=41;
static const int RX_PINS[2]={1,6}, TX_PINS[2]={2,5}; // validated Grove first
static constexpr uint32_t BAUD=115200;
static HardwareSerial chain(1);
static uint8_t pinProfile=0;static bool pinLocked=false;
static uint32_t profileAt=0;
static uint16_t trackIndex=0;
static const uint8_t* SONG=SONG_CATALOG[0].data;
static uint32_t SONG_SIZE=SONG_CATALOG[0].size;
static uint32_t endOfSong=0,pos=0,beginSong=0,loopPoint=0;
static uint32_t snClock=0,ayClock=0,startUs=0,waitSamples=0;
static uint8_t snCount=0,ayCount=0,virtualChannels=0;
static uint64_t elapsedSamples=0;
static bool playing=false,topologyReady=false,chainFault=false;
static uint8_t deviceCount=0,probeId=1,probeRetry=0,initId=1,initStep=0,initRetries=0;
static uint32_t typeMask=0,probeSent=0,initSent=0;
static bool probing=false,initializing=false,checkActive=false,checkDone=false,startQueued=false;
static uint8_t checkId=1,checkStep=1,checkRetries=0;
static uint32_t checkSent=0,checkHeld=0;
static uint8_t serialBuf[48]={};static uint8_t serialUsed=0;
static uint32_t rxBytes=0,rxFrames=0,rxBad=0,txBytes=0;
static bool buttonPrev=true;

struct Voice {
 uint16_t period=0,hz=0,desiredHz=0,appliedHz=0;
 uint8_t attenuation=15,desiredDuty=0,appliedDuty=0;
 bool desiredOn=false,active=false,forceOff=false;
 uint32_t quietUntil=0,noiseOffAt=0;
 bool noiseQueued=false;
 uint32_t onACK=0,offACK=0,muted=0,noiseOnsets=0;
 uint8_t ledApplied=255;uint32_t ledAt=0,ledPackets=0;
};
static Voice voice[MAX_BUZZERS];
struct SN {uint16_t period[3]={};uint8_t att[4]={15,15,15,15};uint8_t latch=0,type=0,noiseMode=0;};
struct AY {uint8_t r[16]={};uint64_t envStarted=0;uint16_t envPeriod=1;uint8_t envShape=0;};
static SN sn[MAX_SN];static AY ay[MAX_AY];
struct Pending {
 bool active=false;uint8_t id=0,cmd=0,len=0,bytes[5]={},attempts=0;
 uint16_t hz=0;uint8_t duty=0,led=0;bool on=false;uint32_t sent=0;
};
static Pending pending;
static uint8_t audioRound=0,ledRound=0;
static uint32_t ledBusAt=0,controlRetries=0;

static void frame(uint8_t id,uint8_t cmd,const uint8_t* d=nullptr,uint8_t n=0){
 uint8_t b[16]={0xAA,0x55,(uint8_t)(3+n),0,id,cmd};uint8_t sum=id+cmd;
 for(uint8_t i=0;i<n;i++){b[6+i]=d[i];sum=(uint8_t)(sum+d[i]);}
 b[6+n]=sum;b[7+n]=0x55;b[8+n]=0xAA;
 chain.write(b,(size_t)(9+n));txBytes+=9+n;
}
static void send(uint8_t id,uint8_t cmd,const uint8_t* data,uint8_t count,
                 uint16_t hz=0,uint8_t duty=0,bool on=false,uint8_t led=0){
 pending=Pending{};pending.active=true;pending.id=id;pending.cmd=cmd;pending.len=count;
 pending.hz=hz;pending.duty=duty;pending.on=on;pending.led=led;
 for(uint8_t i=0;i<count;i++)pending.bytes[i]=data[i];
 frame(id,cmd,data,count);pending.sent=millis();
}
static void countRequest(){uint8_t z=0;frame(0xFF,0xFE,&z,1);}
static void selectUart(uint8_t profile){
 chain.end();serialUsed=0;
 pinMode(TX_PINS[pinProfile],INPUT);pinMode(RX_PINS[pinProfile],INPUT);
 pinProfile=profile;chain.begin(BAUD,SERIAL_8N1,RX_PINS[profile],TX_PINS[profile]);
 profileAt=millis();Serial.printf("R21 UART RX=%d TX=%d\n",RX_PINS[profile],TX_PINS[profile]);
}
static void muteAll(){for(auto &v:voice){v.desiredOn=false;v.noiseQueued=false;v.noiseOffAt=0;v.forceOff=v.active;}}
static void invalidate(bool attemptOff){
 playing=false;topologyReady=false;probing=initializing=checkActive=checkDone=false;
 pending.active=false;startQueued=false;deviceCount=0;typeMask=0;
 if(attemptOff){for(uint8_t i=0;i<MAX_BUZZERS;i++)if(voice[i].active){uint8_t z=0;frame(i+1,0x37,&z,1);}}
 for(auto &v:voice)v=Voice{};
}
static void nextProbe(){probing=true;probeId=1;probeRetry=0;typeMask=0;frame(probeId,0xFB);probeSent=millis();}
static void nextInit(){uint8_t d=initStep?0:1;frame(initId,initStep?0x37:0x30,&d,1);initSent=millis();}
static uint8_t checkCmd(){switch(checkStep){case 1:return 0x22;case 2:return 0x20;case 3:return 0x33;case 4:return 0x35;case 5:case 7:return 0x37;default:return 0;}}
static void checkSend(){
 static const uint16_t notes[4]={440,554,659,880};
 static const uint8_t rgb[4][3]={{0,100,20},{15,65,100},{100,40,0},{70,0,100}};
 uint8_t d[5]={};uint8_t n=0;const uint8_t slot=(checkId-1)%4;
 switch(checkStep){
 case 1:d[0]=35;d[1]=0;n=2;break;
 case 2:d[0]=0;d[1]=1;memcpy(d+2,rgb[slot],3);n=5;break;
 case 3:d[0]=(uint8_t)notes[slot];d[1]=(uint8_t)(notes[slot]>>8);n=2;break;
 case 4:d[0]=TONE_DUTY;n=1;break;
 case 5:d[0]=1;n=1;break;
 case 7:d[0]=0;n=1;break;
 default:return;
 }
 frame(checkId,checkCmd(),d,n);checkSent=millis();
}
static void beginCheck(){checkActive=true;checkDone=false;checkId=1;checkStep=1;checkRetries=0;checkSend();
 Serial.printf("R21 integrated audio+LED check: %u nodes\n",deviceCount);
}
static void checkAck(uint8_t id,uint8_t cmd,uint8_t status){
 if(!checkActive || id!=checkId || cmd!=checkCmd() || checkStep==6)return;
 if(status!=1){Serial.printf("R21 CHECK rejected id=%u step=%u status=%u\n",id,checkStep,status);invalidate(true);chainFault=true;return;}
 checkRetries=0;
 if(checkStep==5){checkStep=6;checkHeld=millis();return;}
 if(checkStep==7){
   if(checkId==deviceCount){checkActive=false;checkDone=true;for(uint8_t i=0;i<deviceCount;i++)voice[i].ledApplied=255;
      Serial.printf("R21 CHECK PASS: %u independent nodes with RGB and ON/OFF ACK\n",deviceCount);return;}
   ++checkId;checkStep=1;
 }else ++checkStep;
 checkSend();
}
static void serviceCheck(){
 if(!checkActive)return;
 if(checkStep==6){if(millis()-checkHeld>=450){checkStep=7;checkSend();}return;}
 if(millis()-checkSent>=600){if(checkRetries++<2)checkSend();else {Serial.printf("R21 CHECK timeout id=%u step=%u\n",checkId,checkStep);invalidate(true);countRequest();}}
}
static void musicAck(uint8_t id,uint8_t cmd,uint8_t status){
 if(!pending.active || id!=pending.id || cmd!=pending.cmd)return;
 if(status!=1){Serial.printf("R21 command rejected id=%u cmd=%02X status=%u\n",id,cmd,status);pending.active=false;invalidate(true);countRequest();return;}
 Voice &v=voice[id-1];
 if(cmd==0x33)v.appliedHz=pending.hz;
 if(cmd==0x35)v.appliedDuty=pending.duty;
 if(cmd==0x20){v.ledApplied=pending.led;v.ledPackets++;}
 if(cmd==0x37){
   v.active=pending.on;
   if(pending.on){++v.onACK;if(((id-1)&3)==3){v.noiseQueued=false;v.noiseOffAt=millis()+NOISE_MS;}}
   else{++v.offACK;v.forceOff=false;v.quietUntil=millis()+22;v.noiseOffAt=0;}
 }
 pending.active=false;
}
static void pollChain(){
 while(chain.available()){
   uint8_t b=(uint8_t)chain.read();++rxBytes;
   if(!serialUsed && b!=0xAA)continue;
   if(serialUsed==1 && b!=0x55){serialUsed=(b==0xAA)?1:0;continue;}
   if(serialUsed>=sizeof(serialBuf)){serialUsed=0;++rxBad;continue;}
   serialBuf[serialUsed++]=b;
   if(serialUsed<4)continue;
   uint16_t len=serialBuf[2]|((uint16_t)serialBuf[3]<<8);
   if(len<3 || (size_t)(len+6)>sizeof(serialBuf)){serialUsed=0;++rxBad;continue;}
   if(serialUsed<len+6)continue;
   uint8_t crc=0;for(uint8_t x=4;x<3+len;x++)crc+=serialBuf[x];
   if(serialBuf[len+4]==0x55 && serialBuf[len+5]==0xAA && crc==serialBuf[len+3]){
     ++rxFrames;pinLocked=true;
     uint8_t id=serialBuf[4],cmd=serialBuf[5];
     if(cmd==0xFC){Serial.println("R21 topology changed");invalidate(true);chainFault=false;countRequest();}
     else if(id==0xFF && cmd==0xFE && len==4){
       uint8_t n=serialBuf[6];
       if(n<1 || n>MAX_BUZZERS){Serial.printf("R21 unsafe/unsupported bus count %u (cap=%u)\n",n,MAX_BUZZERS);invalidate(true);chainFault=true;}
       else if(n!=deviceCount || (!topologyReady && !probing && !initializing && !checkActive)){
         if(topologyReady && n!=deviceCount){invalidate(true);}
         deviceCount=n;chainFault=false;nextProbe();Serial.printf("R21 enumerated %u nodes, model probes started\n",n);
       }
     }else if(probing && id==probeId && cmd==0xFB && len==5){
       uint16_t model=serialBuf[6]|((uint16_t)serialBuf[7]<<8);
       if(model!=0x000B){Serial.printf("R21 non-Buzzer id=%u type=%04X; safe stop\n",id,model);invalidate(true);chainFault=true;}
       else{
         typeMask|=(uint32_t)1u<<(probeId-1);
         if(probeId==deviceCount){probing=false;initializing=true;initId=1;initStep=0;initRetries=0;nextInit();}
         else{++probeId;probeRetry=0;frame(probeId,0xFB);probeSent=millis();}
       }
     }else if(initializing && id==initId && len==4 && cmd==(initStep?0x37:0x30)){
       if(serialBuf[6]!=1){Serial.printf("R21 init rejected ID=%u step=%u\n",id,initStep);invalidate(true);chainFault=true;}
       else if(initStep==0){initStep=1;initRetries=0;nextInit();}
       else if(initId<deviceCount){++initId;initStep=0;initRetries=0;nextInit();}
       else{initializing=false;topologyReady=true;Serial.printf("R21 READY count=%u typeMask=%04lX\n",deviceCount,(unsigned long)typeMask);beginCheck();}
     }else if(checkActive && id==checkId && len==4)checkAck(id,cmd,serialBuf[6]);
     else if(pending.active && id==pending.id && cmd==pending.cmd && len==4)musicAck(id,cmd,serialBuf[6]);
   }else ++rxBad;
   serialUsed=0;
 }
 if(probing && millis()-probeSent>650){if(probeRetry++<2){frame(probeId,0xFB);probeSent=millis();}else{Serial.printf("R21 probe timeout id=%u\n",probeId);invalidate(true);countRequest();}}
 if(initializing && millis()-initSent>650){if(initRetries++<2)nextInit();else{Serial.printf("R21 init timeout id=%u\n",initId);invalidate(true);countRequest();}}
}

static uint32_t le32(uint32_t at){return (uint32_t)SONG[at]|((uint32_t)SONG[at+1]<<8)|((uint32_t)SONG[at+2]<<16)|((uint32_t)SONG[at+3]<<24);}
static uint8_t snBase(uint8_t i){return i*4;}
static uint8_t ayBase(uint8_t i){return (snCount+i)*4;}
static bool activeLane(uint8_t lane){return lane<virtualChannels && lane<deviceCount;}
static void setAtt(uint8_t lane,uint8_t att){
 Voice &v=voice[lane];const uint8_t previous=v.attenuation;
 v.attenuation=att;
 if((lane&3)==3 && previous==15 && att<15){v.noiseQueued=true;v.noiseOnsets++;}
 if(att==15 && previous!=15){v.muted++;if(v.active || v.desiredOn || (pending.active && pending.id==lane+1 && pending.cmd==0x37 && pending.on))v.forceOff=true;
   if((lane&3)==3)v.noiseQueued=false;}
}
static void noiseAttack(uint8_t lane){
 if(voice[lane].attenuation<15){voice[lane].noiseQueued=true;voice[lane].noiseOnsets++;}
}
static void snWrite(uint8_t chip,uint8_t x){
 if(chip>=snCount)return;
 SN &s=sn[chip];const uint8_t base=snBase(chip);
 if(x&0x80){s.latch=(x>>5)&3;s.type=(x>>4)&1;}
 uint8_t lane=base+s.latch;
 if(s.type){s.att[s.latch]=x&15;setAtt(lane,x&15);}
 else if(s.latch==3){uint8_t mode=x&7;if(mode!=s.noiseMode){noiseAttack(base+3);s.noiseMode=mode;}}
 else if(x&0x80){s.period[s.latch]=(s.period[s.latch]&0x3F0)|(x&0x0F);}
 else{s.period[s.latch]=(s.period[s.latch]&0x0F)|((uint16_t)(x&0x3F)<<4);}
 if(s.latch<3)voice[lane].period=s.period[s.latch];
}
static uint8_t ayEnvelope(const AY& a){
 const uint64_t age=elapsedSamples>=a.envStarted?elapsedSamples-a.envStarted:0;
 const uint64_t steps=(age*(uint64_t)ayClock)/(44100ULL*256ULL*(a.envPeriod?a.envPeriod:1));
 uint8_t shape=a.envShape&15;
 bool cont=shape&8,attack=shape&4,alternate=shape&2,hold=shape&1;
 uint64_t cycle=steps/16;uint8_t part=steps%16;
 if(!cont && cycle)return 0;
 if(hold && cycle){if(alternate)attack=!attack;return attack?15:0;}
 if(alternate && (cycle&1))attack=!attack;
 return attack?part:(uint8_t)(15-part);
}
static void ayRefresh(uint8_t chip){
 if(chip>=ayCount)return;
 AY &a=ay[chip];uint8_t env=ayEnvelope(a),noiseVolume=0;uint8_t base=ayBase(chip);
 for(uint8_t ch=0;ch<3;ch++){
   uint8_t r=a.r[8+ch]&0x1F;uint8_t amp=(r&0x10)?env:(r&0x0F);
   bool tone=(a.r[7]&(1u<<ch))==0,noise=(a.r[7]&(1u<<(ch+3)))==0;
   uint16_t period=(uint16_t)a.r[ch*2]|((uint16_t)(a.r[ch*2+1]&0x0F)<<8);
   if(!period)period=1;
   voice[base+ch].period=period;
   setAtt(base+ch,(uint8_t)(15-(tone?amp:0)));
   if(noise && amp>noiseVolume)noiseVolume=amp;
 }
 setAtt(base+3,(uint8_t)(15-noiseVolume));
}
static void ayWrite(uint8_t chip,uint8_t reg,uint8_t data){
 if(chip>=ayCount || reg>=16)return;
 AY &a=ay[chip];uint8_t old=a.r[reg];
 if(reg==1 || reg==3 || reg==5 || reg==13)data&=15;
 if(reg==6)data&=31;
 a.r[reg]=data;
 if(reg==11||reg==12){a.envPeriod=(uint16_t)a.r[11]|((uint16_t)a.r[12]<<8);if(!a.envPeriod)a.envPeriod=1;}
 if(reg==13){a.envShape=data;a.envStarted=elapsedSamples;}
 if(reg==6 && old!=data)noiseAttack(ayBase(chip)+3);
 if(reg<=13)ayRefresh(chip);
}
static void syncLanes(){
 for(uint8_t i=0;i<virtualChannels;i++){
   Voice &v=voice[i];
   if((i&3)==3){v.desiredHz=NOISE_HZ;v.desiredOn=v.noiseQueued || (v.active && v.noiseOffAt!=0);
      v.desiredDuty=v.desiredOn?NOISE_DUTY:0;}
   else{
     uint32_t clk=i<snCount*4?snClock:ayClock;
     uint32_t divider=i<snCount*4?32:16;
     uint32_t hz=v.period?((uint64_t)clk+((uint64_t)divider*v.period)/2)/((uint64_t)divider*v.period):0;
     v.desiredHz=(hz>=100 && hz<=10000)?(uint16_t)hz:0;
     v.desiredOn=v.attenuation<15 && v.desiredHz>0;
     v.desiredDuty=v.desiredOn?TONE_DUTY:0;
   }
 }
}
static void audioService(){
 if(!topologyReady || !checkDone || checkActive || chainFault)return;
 for(uint8_t i=0;i<deviceCount;i++)if(voice[i].noiseOffAt && (int32_t)(millis()-voice[i].noiseOffAt)>=0){
   voice[i].noiseOffAt=0;voice[i].desiredOn=false;voice[i].forceOff=voice[i].active;
 }
 if(pending.active){
   if(millis()-pending.sent>180){
     if(pending.attempts>=2){Serial.printf("R21 audio ACK timeout id=%u cmd=%02X\n",pending.id,pending.cmd);pending.active=false;invalidate(true);countRequest();}
     else{++pending.attempts;++controlRetries;frame(pending.id,pending.cmd,pending.bytes,pending.len);pending.sent=millis();}
   }
   return;
 }
 // Highest priority: acknowledged OFF. A short mute edge must not disappear.
 for(uint8_t n=0;n<deviceCount;n++){
   uint8_t i=(audioRound+n)%deviceCount;Voice &v=voice[i];
   if((v.forceOff || !v.desiredOn) && v.active){uint8_t zero=0;send(i+1,0x37,&zero,1);audioRound=(i+1)%deviceCount;return;}
 }
 for(uint8_t n=0;n<deviceCount;n++){
   uint8_t i=(audioRound+n)%deviceCount;Voice &v=voice[i];
   if(v.forceOff && !v.active)v.forceOff=false;
   if(!v.desiredOn || v.forceOff || (int32_t)(millis()-v.quietUntil)<0)continue;
   if(v.desiredHz!=v.appliedHz){uint8_t d[2]={(uint8_t)v.desiredHz,(uint8_t)(v.desiredHz>>8)};send(i+1,0x33,d,2,v.desiredHz);audioRound=(i+1)%deviceCount;return;}
   if(v.desiredDuty!=v.appliedDuty){uint8_t duty=v.desiredDuty;send(i+1,0x35,&duty,1,0,duty);audioRound=(i+1)%deviceCount;return;}
   if(!v.active){uint8_t on=1;send(i+1,0x37,&on,1,0,0,true);audioRound=(i+1)%deviceCount;return;}
 }
}
static void ledService(){
 if(!topologyReady || !checkDone || checkActive || chainFault || pending.active || !deviceCount)return;
 const uint32_t now=millis();if(now-ledBusAt<40)return;
 static const uint8_t levels[6]={0,17,31,49,73,100};
 static const uint8_t colors[4][3]={{0,100,18},{12,65,100},{100,47,0},{83,0,100}};
 for(uint8_t n=0;n<deviceCount;n++){
   uint8_t i=(ledRound+n)%deviceCount;Voice &v=voice[i];
   uint8_t want=0;
   if(playing && activeLane(i) && v.attenuation<15 && ((i&3)==3 || v.desiredHz!=0))want=(15-v.attenuation+2)/3;
   if(want>5)want=5;
   if(want==v.ledApplied || (want && v.ledApplied!=255 && now-v.ledAt<140))continue;
   const uint8_t *rgb=colors[i%4];uint8_t data[5]={0,1,
     (uint8_t)((rgb[0]*levels[want]+50)/100),
     (uint8_t)((rgb[1]*levels[want]+50)/100),
     (uint8_t)((rgb[2]*levels[want]+50)/100)};
   send(i+1,0x20,data,5,0,0,false,want);v.ledAt=ledBusAt=now;ledRound=(i+1)%deviceCount;return;
 }
}
static bool preflight(uint32_t from,uint32_t end,uint32_t loop){
 uint32_t p=from;bool ended=false,loopOk=loop==0;
 while(p<end){
   if(p==loop)loopOk=true;
   uint8_t op=SONG[p++],need=0;
   if(op==0x50||op==0x4F){if(!snCount)return false;need=1;}
   else if(op==0x30 || op==0x3F){if(snCount!=2)return false;need=1;}
   else if(op==0xA0){if(!ayCount || p+2>end)return false;
     uint8_t reg=SONG[p];uint8_t slot=(reg&0x80)?1:0;
     if(slot>=ayCount || (reg&0x7F)>=16)return false;
     need=2;}
   else if(op==0x31){if(!ayCount || p>=end || ((SONG[p]>>7)>=ayCount))return false;need=1;}
   else if(op==0x61)need=2;
   else if(op==0x62 || op==0x63 || (op>=0x70 && op<=0x7F)){}
   else if(op==0x66){ended=true;break;}
   else return false;
   if(p+need>end)return false;
   p+=need;
 }
 return ended && (!loop || (loop>=from && loop<p && loopOk));
}
static bool start(){
 if(checkActive){startQueued=true;Serial.println("R21 play queued until node check ends");return false;}
 if(!topologyReady || !checkDone || chainFault){Serial.println("R21 play blocked: chain not ready");return false;}
 if(SONG_SIZE<0x40 || memcmp(SONG,"Vgm ",4))return false;
 uint32_t eof=le32(4)+4,version=le32(8);
 if(eof<0x40 || eof>SONG_SIZE)return false;
 uint32_t startAt=0x40;
 if(version>=0x150){uint32_t offset=le32(0x34);if(offset)startAt=0x34+offset;}
 if(startAt>=eof)return false;
 uint32_t snRaw=le32(0x0C),ayRaw=(version>=0x151 && startAt>=0x80 && eof>=0x80)?le32(0x74):0;
 snClock=snRaw&0x3FFFFFFF;ayClock=ayRaw&0x3FFFFFFF;
 snCount=snClock?((snRaw&0x40000000)?2:1):0;
 ayCount=ayClock?((ayRaw&0x40000000)?2:1):0;
 virtualChannels=4*(snCount+ayCount);
 if(!virtualChannels || virtualChannels>MAX_BUZZERS){Serial.println("R21 unsupported chip count");return false;}
 if(ayCount){uint8_t model=SONG[0x78];if(!(model==0 || model==1 || model==2 || (model>=0x10 && model<=0x13))){Serial.println("R21 AY subtype unsupported");return false;}}
 uint32_t loop=le32(0x1C)?(0x1C+le32(0x1C)):0;
 if(!preflight(startAt,eof,loop)){Serial.println("R21 unsupported command, no partial playback");return false;}
 // Preflight succeeded; now commit state transition.
 playing=false;muteAll();
 for(auto &s:sn)s=SN{};
 for(auto &a:ay){a=AY{};a.r[7]=0x3F;}
 for(auto &v:voice){v.period=0;v.attenuation=15;v.desiredHz=0;v.desiredOn=false;v.desiredDuty=0;v.noiseQueued=false;v.noiseOffAt=0;v.forceOff=v.active;}
 beginSong=startAt;endOfSong=eof;loopPoint=loop;pos=startAt;waitSamples=0;elapsedSamples=0;startUs=micros();playing=true;
 Serial.printf("R21 PLAY %u/%u %s: SNx%u AYx%u logical=%u physical=%u; mapped=%u\n",
  (unsigned)(trackIndex+1),(unsigned)SONG_COUNT,SONG_CATALOG[trackIndex].name,
  snCount,ayCount,virtualChannels,deviceCount,
  (unsigned)(virtualChannels<deviceCount?virtualChannels:deviceCount));
 if(virtualChannels>deviceCount)Serial.printf("R21 capacity: %u virtual lanes; %u active, rest not rendered\n",virtualChannels,deviceCount);
 return true;
}
static void stop(){playing=false;muteAll();Serial.println("R21 STOP");}
static void useTrack(uint16_t index){trackIndex=index%SONG_COUNT;SONG=SONG_CATALOG[trackIndex].data;SONG_SIZE=SONG_CATALOG[trackIndex].size;}
static void playNext(){stop();useTrack((trackIndex+1)%SONG_COUNT);start();}
static bool need(uint32_t n){return n<=endOfSong && pos<=endOfSong-n;}
static void step(){
 if(!need(1)){stop();return;}
 uint8_t op=SONG[pos++];
 if(op==0x50 || op==0x30){if(!need(1)){stop();return;}snWrite(op==0x30?1:0,SONG[pos++]);}
 else if(op==0xA0){if(!need(2)){stop();return;}uint8_t reg=SONG[pos++],val=SONG[pos++];ayWrite((reg&0x80)?1:0,reg&0x7F,val);}
 else if(op==0x4F || op==0x3F || op==0x31){if(!need(1)){stop();return;}pos++;}
 else if(op==0x61){if(!need(2)){stop();return;}waitSamples=SONG[pos]|((uint16_t)SONG[pos+1]<<8);pos+=2;}
 else if(op==0x62)waitSamples=735;
 else if(op==0x63)waitSamples=882;
 else if(op>=0x70 && op<=0x7F)waitSamples=(op&15)+1;
 else if(op==0x66){Serial.printf("R21 END %u\n",trackIndex);playNext();}
 else{Serial.printf("R21 runtime unknown opcode %02X\n",op);stop();}
}
static void pump(){
 if(!playing)return;
 uint32_t now=micros();
 for(uint16_t budget=0;budget<256 && playing;budget++){
   if(waitSamples){
     syncLanes();
     uint64_t due=((elapsedSamples+(uint64_t)waitSamples)*1000000ULL)/44100ULL;
     if(due>UINT32_MAX){Serial.println("R21 track too long for micros timer");stop();break;}
     if((uint32_t)(now-startUs)<(uint32_t)due)break;
     elapsedSamples+=waitSamples;waitSamples=0;
     for(uint8_t i=0;i<ayCount;i++)ayRefresh(i);
   }else{uint16_t old=trackIndex;step();if(trackIndex!=old)break;}
 }
 syncLanes();
}
void setup(){
 Serial.begin(115200);pinMode(BUTTON_PIN,INPUT_PULLUP);
 selectUart(0);delay(250);frame(0xFF,0xFD);countRequest();
 Serial.printf("ChainVGM4 R21 MULTICHIP DYNAMIC: %u tracks; 1..%u buzzers, SNx2 + AYx2; short=PLAY/NEXT long=STOP\n",(unsigned)SONG_COUNT,MAX_BUZZERS);
 for(uint16_t i=0;i<SONG_COUNT;i++)Serial.printf("%u %s (%lu bytes)\n",i+1,SONG_CATALOG[i].name,(unsigned long)SONG_CATALOG[i].size);
}
void loop(){
 pollChain();serviceCheck();
 if(checkDone && startQueued){startQueued=false;start();}
 if(!pinLocked && !playing && millis()-profileAt>=3500){invalidate(false);selectUart(1-pinProfile);frame(0xFF,0xFD);countRequest();}
 static uint32_t lastEnum=0;
 if(!topologyReady && !probing && !initializing && !chainFault && millis()-lastEnum>=1000){lastEnum=millis();countRequest();}
 static uint32_t changed=0,pressed=0;static bool stable=true;
 bool raw=digitalRead(BUTTON_PIN);if(raw!=buttonPrev)changed=millis();buttonPrev=raw;
 if(raw!=stable && millis()-changed>=25){
  stable=raw;
  if(!stable)pressed=millis();
  else if(millis()-pressed>=900)stop();
  else if(playing)playNext();
  else start();
 }
 pump();audioService();ledService();
 static uint32_t report=0;
 if(millis()-report>=5000){report=millis();
   Serial.printf("R21 BUS count=%u ready=%u check=%u mask=%04lX RX=%lu frames=%lu bad=%lu TX=%lu UART=%d/%d\n",
      deviceCount,topologyReady,checkDone,(unsigned long)typeMask,(unsigned long)rxBytes,(unsigned long)rxFrames,
      (unsigned long)rxBad,(unsigned long)txBytes,RX_PINS[pinProfile],TX_PINS[pinProfile]);
   Serial.printf("R21 MUSIC track=%u SNx%u AYx%u logical=%u physical=%u playing=%u retries=%lu pending=%u\n",
     trackIndex,snCount,ayCount,virtualChannels,deviceCount,playing,(unsigned long)controlRetries,pending.active);
   for(uint8_t i=0;i<deviceCount;i++)Serial.printf("R21 CH%u hz=%u att=%u on=%u ACK on=%lu off=%lu LED=%u noise=%lu\n",
      i,voice[i].appliedHz,voice[i].attenuation,voice[i].active,(unsigned long)voice[i].onACK,
      (unsigned long)voice[i].offACK,voice[i].ledApplied,(unsigned long)voice[i].noiseOnsets);
 }
 delayMicroseconds(100);
}
