#undef NDEBUG
#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
static int allocation_fails;
static void *test_alloc(size_t size){return allocation_fails?NULL:malloc(size);}
#define RP_PNG_ALLOC test_alloc
#define RP_PNG_FREE free
#include "retro_presentation/png.h"
typedef struct Output{unsigned char bytes[1024];size_t used;int fail;} Output;
static int sink(void *user,const void *bytes,size_t size){
    Output *out=(Output*)user;if(out->fail||size>sizeof out->bytes-out->used)return 0;
    memcpy(out->bytes+out->used,bytes,size);out->used+=size;return 1;
}
int main(void){
    const uint32_t padded[]={0xff123456,0xffabcdef,0xff000000,0xff102030,0xff405060,0xff000000};
    const uint32_t tight[]={0xff123456,0xffabcdef,0xff102030,0xff405060};
    Output a={{0},0,0},b={{0},0,0};
    assert(!rp_png_write_argb_sink(sink,&a,padded,2,2,3));
    assert(!rp_png_write_argb_sink(sink,&b,tight,2,2,2));
    assert(a.used==b.used&&!memcmp(a.bytes,b.bytes,a.used));
    assert(a.used==82&&!memcmp(a.bytes,"\x89PNG\r\n\x1a\n",8));
    assert(a.bytes[16]==0&&a.bytes[19]==2&&a.bytes[23]==2);
    const unsigned char rgb[]={0,0x12,0x34,0x56,0xab,0xcd,0xef,0,0x10,0x20,0x30,0x40,0x50,0x60};
    assert(!memcmp(a.bytes+48,rgb,sizeof rgb));
    const uint8_t rgba_padded[]={0x12,0x34,0x56,0,0xab,0xcd,0xef,0x7f,9,9,9,9,
                                0x10,0x20,0x30,0x80,0x40,0x50,0x60,0xff,9,9,9,9};
    const uint8_t rgba_tight[]={0x12,0x34,0x56,0,0xab,0xcd,0xef,0x7f,
                               0x10,0x20,0x30,0x80,0x40,0x50,0x60,0xff};
    const uint8_t rgba_rows[]={0,0x12,0x34,0x56,0,0xab,0xcd,0xef,0x7f,
                              0,0x10,0x20,0x30,0x80,0x40,0x50,0x60,0xff};
    Output r={{0},0,0},t={{0},0,0};
    assert(!rp_png_write_rgba_sink(sink,&r,rgba_padded,2,2,12));
    assert(!rp_png_write_rgba_sink(sink,&t,rgba_tight,2,2,8));
    assert(r.used==86&&r.used==t.used&&!memcmp(r.bytes,t.bytes,r.used));
    assert(r.bytes[25]==6&&!memcmp(r.bytes+48,rgba_rows,sizeof rgba_rows));
    assert(rp_png_write_rgba_sink(sink,&t,rgba_tight,2,2,7)==-1);
    assert(rp_png_write_rgba_sink(sink,&t,NULL,2,2,8)==-1);
    t.fail=1;assert(rp_png_write_rgba_sink(sink,&t,rgba_tight,2,2,8)==-1);
    b.fail=1;assert(rp_png_write_argb_sink(sink,&b,tight,2,2,2)==-1);
    allocation_fails=1;assert(rp_png_write_argb_sink(sink,&b,tight,2,2,2)==-1);allocation_fails=0;
    assert(rp_png_write_argb_sink(sink,&b,NULL,2,2,2)==-1);
    assert(rp_png_write_argb_sink(sink,&b,tight,0,2,2)==-1);
    assert(rp_png_write_argb_sink(sink,&b,tight,2,2,1)==-1);
    assert(rp_png_write_argb_sink(sink,&b,tight,INT_MAX,INT_MAX,INT_MAX)==-1);
    assert(rp_png_write_argb("missing-dir/capture.png",tight,2,2,2)==-1);
    assert(rp_png_write_rgba("missing-dir/capture.png",rgba_tight,2,2,8)==-1);
    return 0;
}
