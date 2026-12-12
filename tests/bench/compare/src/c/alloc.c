#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static long long now_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (long long)t.tv_sec*1000000+t.tv_nsec/1000;}
#define KEEP(x) __asm__ volatile("" : "+r"(x))

typedef struct { long long x, y; } Point;
int main(void){ long long t=now_us(); long long n=@N@; KEEP(n); long long sum=0;
 for(long long i=0;i<n;i++){ Point *p=malloc(sizeof(Point)); KEEP(p); p->x=i; p->y=i+1; sum+=p->x+p->y; free(p); }
 t=now_us()-t; printf("%lld\nkernel_us=%lld\n",sum,t); return 0; }
