#include "eote_soften.h"
#include <string.h>
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

enum { WIDEST=1024, TALLEST=512 };
/* colour sums and the number of opaque pixels in four 16 bit lanes */
static inline uint64_t spread(uint32_t c)
{
    return c?UINT64_C(1)<<48|(uint64_t)(c&0xff0000u)<<16|(uint64_t)(c&0xff00u)<<8|(c&0xffu):0;
}
static uint32_t part[EOTE_SOFTEN_MOST+1]; /* 65536/n, rounded up: 255*n/n stays 255 */
static void prepare(void)
{
    if(!part[1])for(unsigned n=1;n<=EOTE_SOFTEN_MOST;++n)part[n]=(65536u+n-1u)/n;
}
/* own + (mean - own) * amount / 128, in all three colours */
#if defined(__SSE2__)
static inline uint32_t towards(uint32_t c,uint64_t sum,int amount)
{
    if(sum>>48==1)return c;              /* alone: 65536 does not fit a lane */
    const __m128i zero=_mm_setzero_si128();
    __m128i own=_mm_unpacklo_epi8(_mm_cvtsi32_si128((int)c),zero);
    __m128i mean=_mm_mulhi_epu16(_mm_loadl_epi64((const __m128i *)&sum),_mm_set1_epi16((short)part[sum>>48]));
    __m128i step=_mm_srai_epi16(_mm_mullo_epi16(_mm_sub_epi16(mean,own),_mm_set1_epi16((short)amount)),7);
    return (uint32_t)_mm_cvtsi128_si32(_mm_packus_epi16(_mm_add_epi16(own,step),zero))|0xff000000u;
}
#else
static inline uint32_t towards(uint32_t c,uint64_t sum,int amount)
{
    uint32_t p=part[sum>>48],out=0xff000000u;
    for(int s=0;s<3;++s) {
        int own=(int)(c>>(8*s)&255u),mean=(int)((uint32_t)(sum>>(16*s)&0xffffu)*p>>16);
        out|=(uint32_t)(own+(((mean-own)*amount)>>7))<<(8*s);
    }
    return out;
}
#endif
void eote_soften_row(uint32_t *low,uint32_t *high,int width,int length,int amount)
{
    uint64_t own[WIDEST+2*EOTE_SOFTEN_MOST];
    int r=length/2;if(r<1||amount<=0||width>WIDEST)return;
    if(r>EOTE_SOFTEN_MOST/2)r=EOTE_SOFTEN_MOST/2;
    prepare();
    memset(own,0,(size_t)r*sizeof *own);memset(own+r+width,0,(size_t)(r+1)*sizeof *own);
    for(int x=0;x<width;++x)own[r+x]=spread(low[x]|high[x]);
    uint64_t sum=0;for(int i=0;i<2*r;++i)sum+=own[i];
    for(int x=0;x<width;++x) {
        sum+=own[2*r+x];
        if(low[x])low[x]=towards(low[x],sum,amount);
        else if(high[x])high[x]=towards(high[x],sum,amount);
        sum-=own[x];
    }
}
void eote_soften_columns(uint32_t *low,uint32_t *high,int stride,int width,int rows,int length,int amount)
{
    static uint32_t ring[EOTE_SOFTEN_MOST][WIDEST];
    static uint64_t sum[WIDEST];
    int r=length/2;if(r<1||amount<=0||width>WIDEST||rows>TALLEST)return;
    if(r>EOTE_SOFTEN_MOST/2)r=EOTE_SOFTEN_MOST/2;
    int n=2*r+1;prepare();memset(sum,0,(size_t)width*sizeof *sum);memset(ring,0,sizeof ring);
    for(int y=-r;y<rows;++y) {
        uint32_t *slot=ring[(y+r)%n];
        const uint32_t *a=y+r<rows?low+(y+r)*stride:NULL,*b=y+r<rows?high+(y+r)*stride:NULL;
        for(int x=0;x<width;++x) {
            uint32_t c=a?a[x]|b[x]:0;
            sum[x]+=spread(c)-spread(slot[x]);slot[x]=c;
        }
        if(y<0)continue;
        uint32_t *l=low+y*stride,*h=high+y*stride;
        for(int x=0;x<width;++x) {
            if(l[x])l[x]=towards(l[x],sum[x],amount);
            else if(h[x])h[x]=towards(h[x],sum[x],amount);
        }
    }
}

void eote_soften_contrast(uint32_t *low,uint32_t *high,int stride,int width,int rows,const int *amount)
{
    enum { ACROSS=16, DOWN=8, HIGH=2*DOWN+1 };
    static uint32_t ring[HIGH][WIDEST];  /* rows of means across */
    static uint64_t sum[WIDEST];
    uint64_t own[WIDEST+2*ACROSS+1];
    int any=0;for(int y=0;y<rows;++y)any|=amount[y]>0;
    if(!any||width>WIDEST)return;
    prepare();memset(sum,0,(size_t)width*sizeof *sum);memset(ring,0,sizeof ring);
    for(int y=-DOWN;y<rows;++y) {
        uint32_t *slot=ring[(y+DOWN)%HIGH];
        if(y+DOWN<rows) {
            const uint32_t *a=low+(y+DOWN)*stride,*b=high+(y+DOWN)*stride;
            memset(own,0,ACROSS*sizeof *own);memset(own+ACROSS+width,0,(ACROSS+1)*sizeof *own);
            for(int x=0;x<width;++x)own[ACROSS+x]=spread(a[x]|b[x]);
            uint64_t row=0;for(int i=0;i<2*ACROSS;++i)row+=own[i];
            for(int x=0;x<width;++x) {
                row+=own[2*ACROSS+x];
                uint32_t mean=own[ACROSS+x]?towards(0xff000000u|(uint32_t)(own[ACROSS+x]>>16&0xff0000u)|(uint32_t)(own[ACROSS+x]>>8&0xff00u)|(uint32_t)(own[ACROSS+x]&0xffu),row,128):0;
                row-=own[x];
                sum[x]+=spread(mean)-spread(slot[x]);slot[x]=mean;
            }
        } else for(int x=0;x<width;++x){sum[x]-=spread(slot[x]);slot[x]=0;}
        if(y<0||amount[y]<=0)continue;
        uint32_t *l=low+y*stride,*h=high+y*stride;
        for(int x=0;x<width;++x) {
            if(l[x])l[x]=towards(l[x],sum[x],amount[y]);
            else if(h[x])h[x]=towards(h[x],sum[x],amount[y]);
        }
    }
}
