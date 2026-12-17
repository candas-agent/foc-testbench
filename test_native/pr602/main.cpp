#include "stub.h"
#include <string.h>
// pin ids: port*16+n
#define PA(n) (n)
#define PB(n) (16+(n))
#define PC(n) (32+(n))
static char T1,T3,T4,T8;
// F103RC subset, from STM32 core 2.7.1 variants/STM32F1xx/F103R(C-D-E)T/PeripheralPins.c
static const PinMap f103[] = {
 {PA(7),&T1,F(1,1)},{PA(7)|ALT1,&T3,F(2,0)},{PA(7)|ALT2,&T8,F(1,1)},
 {PA(8),&T1,F(1,0)},{PA(8)|ALT1,&T1,F(1,0)},
 {PA(9),&T1,F(2,0)},{PA(9)|ALT1,&T1,F(2,0)},
 {PA(10),&T1,F(3,0)},{PA(10)|ALT1,&T1,F(3,0)},
 {PB(0),&T1,F(2,1)},{PB(0)|ALT1,&T3,F(3,0)},{PB(0)|ALT2,&T3,F(3,0)},{PB(0)|ALT3,&T8,F(2,1)},
 {PB(1),&T1,F(3,1)},{PB(1)|ALT1,&T3,F(4,0)},{PB(1)|ALT2,&T3,F(4,0)},{PB(1)|ALT3,&T8,F(3,1)},
 {PB(8),&T4,F(3,0)},{PB(9),&T4,F(4,0)},
 {PB(13),&T1,F(1,1)},{PB(14),&T1,F(2,1)},{PB(15),&T1,F(3,1)},
 {PC(6),&T3,F(1,0)},{PC(6)|ALT1,&T8,F(1,0)},{PC(7),&T3,F(2,0)},{PC(7)|ALT1,&T8,F(2,0)},
 {PC(8),&T3,F(3,0)},{PC(8)|ALT1,&T8,F(3,0)},
 {NC,0,0}};
// B-G431B-ESC1 subset, PeripheralPins_B_G431B_ESC1.c
static const PinMap esc1[] = {
 {PA(8),&T1,F(1,0)},{PA(9),&T1,F(2,0)},{PA(10),&T1,F(3,0)},{PA(12),&T1,F(2,1)},{PB(15),&T1,F(3,1)},{PC(13),&T1,F(1,1)},
 {NC,0,0}};
const PinMap* PinMap_TIM_ptr;
static const char* tn(void*p){return p==&T1?"TIM1":p==&T3?"TIM3":p==&T4?"TIM4":p==&T8?"TIM8":"?";}
static void run(const char* name,const PinMap* tab,int a,int b,int c,int d,int e,int f){
  PinMap_TIM_ptr=tab; int pins[6]={a,b,c,d,e,f}; PinMap* pt[6]={0};
  int s=stm32_findBestTimerCombination(6,pins,pt);
  const char* res;
  if(s<0) res="INIT FAILED (no combination)";
  else if(s<10){ bool ok=true; for(int i=0;i<6;i+=2) if(STM_PIN_CHANNEL(pt[i]->function)!=STM_PIN_CHANNEL(pt[i+1]->function)||pt[i]->peripheral!=pt[i+1]->peripheral) ok=false;
    res= ok? "hardware 6PWM":"hardware path -> INIT FAILED (pair sanity check)"; }
  else res="software 6PWM";
  printf("%-34s score %4d  %-48s", name, s, res);
  if(s>=0) for(int i=0;i<6;i++) printf(" %s_CH%d%s", tn(pt[i]->peripheral), STM_PIN_CHANNEL(pt[i]->function), STM_PIN_INVERTED(pt[i]->function)?"N":"");
  printf("\n");
}
int main(){
  run("F103 gen1 right motor (bench)",f103,PA(10),PB(15),PA(9),PB(14),PA(8),PB(13));
  run("F103 gen1 left motor",f103,PC(6),PA(7),PC(7),PB(0),PC(8),PB(1));
  run("ESC1 (G431)",esc1,PA(8),PC(13),PA(9),PA(12),PA(10),PB(15));
  run("F103 software 6PWM (#61 pins)",f103,PA(8),PA(9),PC(6),PC(7),PB(8),PB(9));
  run("F103 swapped H/L (user error)",f103,PB(13),PA(8),PB(14),PA(9),PB(15),PA(10));
  run("F103 HW mixed timers TIM1/TIM8",f103,PA(8),PB(13),PC(7),PB(0),PA(10),PB(15));
}
