#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static long long now_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (long long)t.tv_sec*1000000+t.tv_nsec/1000;}
#define KEEP(x) __asm__ volatile("" : "+r"(x))

int main(void){ long long t=now_us(); long long n=@N@, passes=@M@; KEEP(n); long long *a=calloc(n,sizeof(long long)); long long total=0;
 for(long long p=0;p<passes;p++){ for(long long i=0;i<n;i++) a[i]=i+p; for(long long i=0;i<n;i++) total+=a[i]; }
 free(a); t=now_us()-t; printf("%lld\nkernel_us=%lld\n",total,t); return 0; }
