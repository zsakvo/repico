// Private implementation, included by image.c after the pinned stb_image.
// Decode to a display-sized 4-bit gray + 4-bit alpha buffer. No partial paint
// on I/O, checksum, truncation or allocation failures.
#include "../reader/vendor/miniz.h"

typedef struct {
    int sw, sh, cw, ch, w, h;
    uint8_t *pixels;
} Sampled;

static int sample_at(int i,int total,int crop,int output)
{
    return (total-crop)/2+(2*i+1)*crop/(2*output);
}

static int sample_row(const Sampled *s,int y)
{
    return sample_at(y,s->sh,s->ch,s->h);
}

static int sample_col(const Sampled *s,int x)
{
    return sample_at(x,s->sw,s->cw,s->w);
}

static inline int gray_alpha(int gray,int alpha)
{
    return ((((gray+8)*241)>>12)<<4) | (((alpha+8)*241)>>12);
}

// Consume all baseline entropy blocks, but IDCT only the luminance samples
// that can contribute to the final monochrome page. Chroma needs no storage.
static bool jpeg_strips(stbi__jpeg *j,Sampled *out)
{
    stbi__context *s=j->s;
    if (!stbi__decode_jpeg_header(j,STBI__SCAN_header) || j->progressive ||
        s->img_x!=(unsigned)out->sw || s->img_y!=(unsigned)out->sh ||
        (s->img_n!=1 && s->img_n!=3) || j->rgb==3) return false;
    int m=stbi__get_marker(j);
    while (!stbi__SOS(m)) {
        if (m==STBI__MARKER_none || !stbi__process_marker(j,m)) return false;
        m=stbi__get_marker(j);
    }
    if (!stbi__process_scan_header(j) || j->scan_n!=s->img_n) return false;
    int nx=j->img_comp[0].h, ny=j->img_comp[0].v;
    if (s->img_n==1 && (nx!=1 || ny!=1)) return false;
    unsigned seen=0;
    for (int i=0;i<j->scan_n;++i) {
        int k=j->order[i];
        if ((seen & (1u<<k)) || j->img_comp[k].h>nx || j->img_comp[k].v>ny) return false;
        seen|=1u<<k;
    }
    stbi__setup_jpeg(j);
    stbi__jpeg_reset(j);
    int top=0;
    for (int y=0;y<out->sh;y+=8*ny) {
        int bottom=top;
        while (bottom<out->h && sample_row(out,bottom)<y+8*ny) ++bottom;
        int left=0;
        for (int x=0;x<out->sw;x+=8*nx) {
            int right=left;
            while (right<out->w && sample_col(out,right)<x+8*nx) ++right;
            for (int i=0;i<j->scan_n;++i) {
                int k=j->order[i], ac=j->img_comp[k].ha, dc=j->img_comp[k].hd;
                for (int row=0;row<j->img_comp[k].v;++row) {
                    for (int col=0;col<j->img_comp[k].h;++col) {
                        short coeff[64];
                        if (!stbi__jpeg_decode_block(j,coeff,&j->huff_dc[dc],&j->huff_ac[ac],
                                j->fast_ac[ac],k,j->dequant[j->img_comp[k].tq])) return false;
                        if (k || left==right || top==bottom) continue;
                        uint8_t block[64];
                        j->idct_block_kernel(block,8,coeff);
                        for (int r=top;r<bottom;++r) {
                            int dy=sample_row(out,r)-y-row*8;
                            if ((unsigned)dy>=8) continue;
                            for (int c=left;c<right;++c) {
                                int dx=sample_col(out,c)-x-col*8;
                                if ((unsigned)dx<8) out->pixels[r*out->w+c]=gray_alpha(block[8*dy+dx],255);
                            }
                        }
                    }
                }
            }
            left=right;
            if (!--j->todo && (x+8*nx<out->sw || y+8*ny<out->sh)) {
                if (j->code_bits<24) stbi__grow_buffer_unsafe(j);
                if (!STBI__RESTART(j->marker)) return false;
                stbi__jpeg_reset(j);
            }
        }
        top=bottom;
    }
    if (j->marker==STBI__MARKER_none) j->marker=stbi__skip_jpeg_junk_at_end(j);
    return stbi__EOI(j->marker);
}

static bool sample_jpeg(stbi__context *in,Sampled *out)
{
    stbi__jpeg *j=STBI_MALLOC(sizeof(*j));
    if (!j) return false;
    memset(j,0,sizeof(*j));
    j->s=in;
    bool ok=jpeg_strips(j,out);
    STBI_FREE(j);
    return ok;
}

typedef struct {
    tinfl_decompressor z;
    uint8_t dict[TINFL_LZ_DICT_SIZE], input[4096];
    uint8_t row[4096*4+1], above[4096*4];
    uint8_t palette[256][4];
    int pos, width, channels, color, row_no, output_row, palette_size;
    size_t offset;
    bool finished;
} PngStream;

uint32_t rd_crc(uint32_t crc,const void *data,size_t bytes);

static bool png_line(PngStream *p,Sampled *out)
{
    uint8_t *pixels=p->row+1, *above=p->above;
    int filter=p->row[0];
    if (p->row_no>=out->sh || filter>4) return false;
    int span=p->channels, w=p->width;
    switch (filter) {
    case 1:
        for (int i=span;i<w;++i) pixels[i]+=pixels[i-span];
        break;
    case 2:
        for (int i=0;i<w;++i) pixels[i]+=above[i];
        break;
    case 3:
        for (int i=0;i<span;++i) pixels[i]+=above[i]>>1;
        for (int i=span;i<w;++i) pixels[i]+=(pixels[i-span]+above[i])>>1;
        break;
    case 4:
        for (int i=0;i<span;++i) pixels[i]+=above[i];
        for (int i=span;i<w;++i) pixels[i]+=stbi__paeth(pixels[i-span],above[i],above[i-span]);
        break;
    }
    if (p->output_row<out->h && sample_row(out,p->output_row)==p->row_no) {
        int den=2*out->w, step=2*out->cw;
        int q0=(out->sw-out->cw)/2+out->cw/den, r0=out->cw%den;
        int qs=step/den, rs=step%den;
        uint8_t *first_line=out->pixels+p->output_row*out->w;
        int col=q0, rem=r0;
        for (int x=0;x<out->w;++x) {
            const uint8_t *v=pixels+col*span;
            int gray, alpha;
            if (p->color==3) {
                if (*v>=p->palette_size) return false;
                v=p->palette[*v];
                gray=stbi__compute_y(v[0],v[1],v[2]);
                alpha=v[3];
            } else {
                gray=span<=2 ? *v : stbi__compute_y(v[0],v[1],v[2]);
                alpha=span==4 ? v[3] : span==2 ? v[1] : 255;
            }
            first_line[x]=(uint8_t)gray_alpha(gray,alpha);
            col+=qs; rem+=rs; if (rem>=den) { rem-=den; ++col; }
        }
        ++p->output_row;
        while (p->output_row<out->h && sample_row(out,p->output_row)==p->row_no) {
            memcpy(out->pixels+p->output_row*out->w,first_line,(size_t)out->w);
            ++p->output_row;
        }
    }
    memcpy(above,pixels,w);
    p->pos=0;
    ++p->row_no;
    return true;
}

static bool png_data(PngStream *p,Sampled *out,size_t size)
{
    size_t at=0;
    while (at<size) {
        size_t n=size-at, bytes=sizeof(p->dict)-p->offset;
        if (p->finished) return false;
        tinfl_status result=tinfl_decompress(&p->z,p->input+at,&n,p->dict,p->dict+p->offset,&bytes,
                           TINFL_FLAG_HAS_MORE_INPUT|TINFL_FLAG_PARSE_ZLIB_HEADER);
        if (result<0 || (!n && !bytes)) return false;
        at+=n;
        const uint8_t *data=p->dict+p->offset;
        p->offset=(p->offset+bytes)%sizeof(p->dict);
        while (bytes) {
            size_t take=p->width+1-p->pos;
            if (take>bytes) take=bytes;
            memcpy(p->row+p->pos,data,take);
            data+=take;
            bytes-=take;
            p->pos+=(int)take;
            if (p->pos==p->width+1 && !png_line(p,out)) return false;
        }
        p->finished=result==TINFL_STATUS_DONE;
    }
    return true;
}

static uint32_t network32(const uint8_t *s)
{
    return (uint32_t)s[0]<<24 | (uint32_t)s[1]<<16 | (uint32_t)s[2]<<8 | s[3];
}

static bool png_chunks(stbi__context *in,Sampled *out,PngStream *p)
{
    uint8_t head[8];
    if (!stbi__check_png_header(in)) return false;
    tinfl_init(&p->z);
    for (unsigned chunk=0;chunk<8192;++chunk) {
        if (!stbi__getn(in,head,8)) return false;
        uint32_t len=network32(head);
        const uint8_t *tag=head+4;
        if (len>16*1024*1024 || (!chunk && (memcmp(tag,"IHDR",4) || len!=13))) return false;
        uint32_t crc=rd_crc(0,tag,4);
        bool data=!memcmp(tag,"IDAT",4);
        for (uint32_t left=len;left;) {
            int count=left<sizeof(p->input) ? left : sizeof(p->input);
            if (!stbi__getn(in,p->input,count)) return false;
            crc=rd_crc(crc,p->input,count);
            if (data && !png_data(p,out,count)) return false;
            left-=count;
        }
        uint8_t sum[4], *v=p->input;
        if (!stbi__getn(in,sum,4) || crc!=network32(sum)) return false;
        if (!chunk) {
            if (network32(v)!=(unsigned)out->sw || network32(v+4)!=(unsigned)out->sh ||
                v[8]!=8 || v[10] || v[11] || v[12]) return false;
            p->color=v[9];
            switch (p->color) {
            case 0: case 3: p->channels=1; break;
            case 2: p->channels=3; break;
            case 4: p->channels=2; break;
            case 6: p->channels=4; break;
            default: return false;
            }
            p->width=p->channels*out->sw;
        } else if (!memcmp(tag,"PLTE",4)) {
            if (!len || len>768 || len%3) return false;
            p->palette_size=len/3;
            for (int i=0;i<p->palette_size;++i) {
                memcpy(p->palette[i],v+i*3,3);
                p->palette[i][3]=255;
            }
        } else if (!memcmp(tag,"tRNS",4)) {
            if (p->color!=3 || len>(unsigned)p->palette_size) return false;
            for (unsigned i=0;i<len;++i) p->palette[i][3]=v[i];
        } else if (!memcmp(tag,"IEND",4)) {
            return !len && p->finished && !p->pos && p->row_no==out->sh && p->output_row==out->h;
        } else if (!data && !(tag[0]&32)) return false;
    }
    return false;
}

static bool sample_png(stbi__context *in,Sampled *out)
{
    PngStream *p=STBI_MALLOC(sizeof(*p));
    if (!p) return false;
    memset(p,0,sizeof(*p));
    bool ok=png_chunks(in,out,p);
    STBI_FREE(p);
    return ok;
}
