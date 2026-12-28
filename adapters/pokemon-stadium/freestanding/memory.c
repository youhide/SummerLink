#include <string.h>
void *memcpy(void *destination,const void *source,size_t n){
    unsigned char *d=destination;const unsigned char *s=source;
    for(size_t i=0;i<n;i++)d[i]=s[i];
    return destination;
}
void *memset(void *destination,int v,size_t n){
    unsigned char *d=destination;
    for(size_t i=0;i<n;i++)d[i]=(unsigned char)v;
    return destination;
}
int memcmp(const void *a,const void *b,size_t n){
    const unsigned char *x=a,*y=b;
    for(size_t i=0;i<n;i++)if(x[i]!=y[i])return (int)x[i]-(int)y[i];
    return 0;
}
