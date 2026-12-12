#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static long long now_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (long long)t.tv_sec*1000000+t.tv_nsec/1000;}
#define KEEP(x) __asm__ volatile("" : "+r"(x))

static long long add(long long a,long long b){ return a+b; }
int main(void){ long long t=now_us(); long long n=@N@; KEEP(n); long long (*volatile f)(long long,long long)=add; long long acc=0;
 for(long long i=0;i<n;i++) acc=f(acc,i);
 t=now_us()-t; printf("%lld\nkernel_us=%lld\n",acc,t); return 0; }
