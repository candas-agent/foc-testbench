// Run by run.sh: cycles (timer 1, no prescaler) and worst error, printed on the serial port of the simulated Uno.
#include <avr/io.h>
#include <avr/sleep.h>
#include <avr/interrupt.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
float _sqrtApprox(float);float _invSqrtApprox(float);float sqrt_dev(float);float sqrt_libm(float);float inv_libm(float);
typedef float(*F)(float);
static void put(const char*s){while(*s){UDR0=*s++;while(!(UCSR0A&(1<<UDRE0)));}}
static volatile float sink;
static float in[64];
static void t1(const char*n,F f){uint32_t sum=0;uint16_t mx=0;for(uint8_t i=0;i<64;i++){float x=in[i];TCNT1=0;sink=x;uint16_t e=TCNT1;TCNT1=0;sink=f(x);uint16_t t=TCNT1;t-=e;sum+=t;if(t>mx)mx=t;}
 char b[80];sprintf(b,"%s mean %lu max %u\n",n,(sum+32)/64,mx);put(b);}
static void err(const char*n,F f,uint8_t inv){float w=0;for(uint32_t i=0x3f800000UL;i<0x40800000UL;i+=40009UL){union{uint32_t i;float f;}u={i};float r=sqrt(u.f);float e=fabs((inv?f(u.f)*r:f(u.f)/r)-1);if(e>w)w=e;}char b[60];sprintf(b,"%s err %ld e-6\n",n,(long)(w*1e6f));put(b);}
static void sp(const char*n,uint32_t i){union U{uint32_t i;float f;}u={i};union U d,a,v;d.f=sqrt_dev(u.f);a.f=_sqrtApprox(u.f);v.f=_invSqrtApprox(u.f);char b[90];sprintf(b,"special %s: dev %08lx new %08lx inv %08lx\n",n,d.i,a.i,v.i);put(b);}
int main(){UCSR0B=1<<TXEN0;TCCR1B=1;float x=1e-4f;for(uint8_t i=0;i<64;i++){in[i]=x;x*=1.24f;}
t1("dev",sqrt_dev);t1("new sqrt",_sqrtApprox);t1("libm sqrt",sqrt_libm);t1("new inv",_invSqrtApprox);t1("1/libm",inv_libm);
err("dev",sqrt_dev,0);err("new",_sqrtApprox,0);err("newinv",_invSqrtApprox,1);
sp("0",0);sp("-0",0x80000000);sp("-1",0xBF800000);sp("-inf",0xFF800000);sp("+inf",0x7F800000);sp("nan",0x7FC00000);sp("1e-40",71362);
cli();sleep_enable();sleep_cpu();}
