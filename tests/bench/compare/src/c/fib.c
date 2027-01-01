#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static long long now_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (long long)t.tv_sec*1000000+t.tv_nsec/1000;}
#define KEEP(x) __asm__ volatile("" : "+r"(x))

static long long fib(long long n){ if(n<2) return n; return fib(n-1)+fib(n-2); }
int main(void){ long long t=now_us(); long long n=@N@; KEEP(n); long long r=fib(n); t=now_us()-t; printf("%lld\nkernel_us=%lld\n",r,t); return 0; }
