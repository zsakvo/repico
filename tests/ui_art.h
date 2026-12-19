// Small deterministic input images, decoded by the firmware's own PNG loader.
#include <assert.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <zlib.h>

static void be32(unsigned char *p, uint32_t n) {
    for (int i=0;i<4;i++) p[i]=(unsigned char)(n>>(24-i*8));
}

static void chunk(FILE *out, const char *type, const unsigned char *bytes, unsigned count) {
    unsigned char field[4];
    be32(field,count);
    assert(fwrite(field,1,4,out)==4 && fwrite(type,1,4,out)==4);
    uLong crc=crc32(0,(const Bytef *)type,4);
    if (count) {
        assert(fwrite(bytes,1,count,out)==count);
        crc=crc32(crc,bytes,count);
    }
    be32(field,(uint32_t)crc);
    assert(fwrite(field,1,4,out)==4);
}

static void landscape(const char *path, int scene) {
    enum { width=684,height=1216 };
    static unsigned char scan[height][width+1];
    uint32_t seed=1;
    int night=scene%2, cx=night ? 154 : 283, cy=scene==2 ? 362 : 223;
    for (int row=0;row<height;row++) {
        int y=row*2/3;
        seed=1664525u*seed+1013904223u;
        int phase=(int)(seed>>24);
        for (int col=0;col<width;col++) {
            int x=col*2/3;
            seed=1664525u*seed+1013904223u;
            int dx=x-cx, dy=y-cy;
            int c=night ? 25+14*(y/106) : 173+12*(y/100);
            if (night && (seed>>21)==0) c=205;
            if (dx*dx+dy*dy<8100 && (scene!=1 || (dx+34)*(dx+34)+(dy+25)*(dy+25)>8650))
                c=scene==2 ? 44 : 255;
            for (int j=0;j<4;j++) {
                double a=x/94.0+1.7*(scene+j);
                double ridge=396+56*j+64*sin(a)+12*cos(3*a)+3*sin(13*a)+(seed>>29);
                if (y>ridge) c=(night ? 93 : 178)-(night ? 21 : 47)*j;
            }
            if (y>=552) {
                int wave=((phase+3*x)/(25+(y-552)/5)*173+phase)%79;
                c=(night ? 99 : 195)-(y-552)/4+wave-37;
                if (abs(dx)<14+(y-552)/3+wave/3 && y%4<2) c=night ? 239 : 255;
                int bx=x-(night ? 322 : 105);
                if (scene<2 && ((y>=556 && y<=653 && bx>=1 && bx<=(y-556)/2) ||
                    (y>=580 && y<=653 && bx<=-4 && -bx<=(y-580)/2) ||
                    (y>=659 && y<=672 && abs(bx-5)<54-(y-659)))) c=10;
            }
            scan[row][col+1]=(unsigned char)c;
        }
    }
    FILE *out=fopen(path,"wb");
    assert(out && fwrite("\211PNG\r\n\032\n",1,8,out)==8);
    unsigned char header[13]={0};
    be32(header,width);
    be32(header+4,height);
    header[8]=8;
    chunk(out,"IHDR",header,13);
    uLongf length=compressBound(sizeof scan);
    unsigned char *buffer=malloc(length);
    assert(buffer && compress2(buffer,&length,&scan[0][0],sizeof scan,1)==Z_OK);
    chunk(out,"IDAT",buffer,(unsigned)length);
    free(buffer);
    chunk(out,"IEND",NULL,0);
    assert(!fclose(out));
}
