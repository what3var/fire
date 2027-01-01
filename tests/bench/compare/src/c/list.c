#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static long long now_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (long long)t.tv_sec*1000000+t.tv_nsec/1000;}
#define KEEP(x) __asm__ volatile("" : "+r"(x))

typedef struct { long long *d; long long len, cap; } List;
static void add(List *l,long long v){ if(l->len==l->cap){ l->cap=l->cap?l->cap*2:4; l->d=realloc(l->d,l->cap*sizeof(long long)); } l->d[l->len++]=v; }
int main(void){ long long t=now_us(); long long n=@N@, rounds=@M@; KEEP(n); long long total=0;
 for(long long r=0;r<rounds;r++){ List l={0,0,0}; for(long long i=0;i<n;i++) add(&l,i); for(long long k=0;k<l.len;k++) total+=l.d[k]; free(l.d); }
 t=now_us()-t; printf("%lld\nkernel_us=%lld\n",total,t); return 0; }
