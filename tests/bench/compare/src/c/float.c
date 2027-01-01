#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static long long now_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (long long)t.tv_sec*1000000+t.tv_nsec/1000;}
#define KEEP(x) __asm__ volatile("" : "+r"(x))

int main(void){ long long t=now_us(); long long n=@N@; KEEP(n); double x=0.0; for(long long i=0;i<n;i++){ x=x+i*0.5-x/3.0; } long long r=(long long)(x*1000.0); t=now_us()-t; printf("%lld\nkernel_us=%lld\n",r,t); return 0; }
