// armbits.h on an ARM Linux machine or under qemu-arm (built by tools/armbits_host.py). The clock is not used.
#include <Arduino.h>
#include "armbits.h"
#include <cstdio>
int main(){ armbits([](const char* n,const Crc& c){ printf("ARMBITS %s %08lx %lu\n",n,(unsigned long)c.c,(unsigned long)c.n);}); }
unsigned long micros(){return 0;} unsigned long millis(){return 0;} void delay(unsigned long){} void delayMicroseconds(unsigned int){}
void sim_out(const char*){}
