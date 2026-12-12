#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static long long now_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (long long)t.tv_sec*1000000+t.tv_nsec/1000;}
#define KEEP(x) __asm__ volatile("" : "+r"(x))

typedef struct { long long count, step; } Counter;
__attribute__((noinline)) static void inc(Counter *c){ c->count=c->count+c->step; }
__attribute__((noinline)) static long long get(Counter *c){ return c->count; }
int main(void){ long long t=now_us(); long long n=@N@; KEEP(n); Counter c={0,2}; for(long long i=0;i<n;i++) inc(&c); long long r=get(&c);
 t=now_us()-t; printf("%lld\nkernel_us=%lld\n",r,t); return 0; }
