#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static long long now_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (long long)t.tv_sec*1000000+t.tv_nsec/1000;}
#define KEEP(x) __asm__ volatile("" : "+r"(x))

int main(void){ long long t=now_us(); long long n=@N@, m=@M@; const char *s="Hello, World, again"; KEEP(s); long long total=0;
 for(long long i=0;i<n;i++){
  const char *q=strchr(s,'o'); long long idx=q?q-s:-1;       /* IndexOf("o") */
  char *sub=malloc(5); memcpy(sub,s+3,4); sub[4]=0;             /* Substring(3,4) */
  total+=idx+(long long)strlen(sub)+(long long)strlen(s); free(sub); }
 char *text=malloc(1); text[0]=0; size_t len=0;
 for(long long i=0;i<m;i++){ char *nt=malloc(len+3); memcpy(nt,text,len); memcpy(nt+len,"ab",3); free(text); text=nt; len+=2; }
 total+=(long long)strlen(text); free(text);
 t=now_us()-t; printf("%lld\nkernel_us=%lld\n",total,t); return 0; }
