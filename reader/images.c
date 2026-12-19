#include "zip.h"
#include <inttypes.h>
#include <errno.h>
#include <sys/stat.h>

// Sniff the bounded header before handing the file to the device's PNG/JPEG
// decoder. Never allocate a pixel buffer in the archive reader.
enum { HEADER = 128*1024 };
typedef struct {
    FILE *file;
    uint8_t head[HEADER], tail[12], jpeg_end[2], block[8192];
    size_t length;
    uint32_t crc;
} Picture;

static int collect(void *context, const uint8_t *data, size_t len)
{
    Picture *pic = context;
    if (pic->file && fwrite(data,1,len,pic->file)!=len) return RD_IO;
    if (pic->length < HEADER) {
        size_t count = HEADER-pic->length;
        memcpy(pic->head+pic->length,data,len<count ? len : count);
    }
    // Accept zero/whitespace padding after a real JPEG end marker.
    size_t last=len;
    while (last && (!data[last-1] || ascii_space(data[last-1]))) --last;
    if (last) {
        pic->jpeg_end[0]=last>1 ? data[last-2] : pic->tail[11];
        pic->jpeg_end[1]=data[last-1];
    }
    if (len>=12) memcpy(pic->tail,data+len-12,12);
    else {
        memmove(pic->tail,pic->tail+len,12-len);
        memcpy(pic->tail+12-len,data,len);
    }
    pic->crc = rd_crc(pic->crc,data,len);
    pic->length += len;
    return RD_OK;
}

static bool dimensions(const Picture *pic, int *w, int *h)
{
    const uint8_t *p = pic->head;
    size_t n = pic->length < HEADER ? pic->length : HEADER;
    uint32_t width=0, height=0;
    if (n>=45 && !memcmp(p,"\x89PNG\r\n\x1a\n",8)) {
        if (rd_be32(p+8)!=13 || memcmp(p+12,"IHDR",4) || rd_crc(0,p+12,17)!=rd_be32(p+29)
            || memcmp(pic->tail+4,"IEND\xae\x42\x60\x82",8)) return false;
        width = rd_be32(p+16);
        height = rd_be32(p+20);
    } else if (n>=12 && rd_be16(p)==0xffd8 && rd_be16(pic->jpeg_end)==0xffd9) {
        size_t pos=2;
        while (pos+4<n && p[pos]==0xff) {
            ++pos;
            if (p[pos]==0xff) continue;
            unsigned kind=p[pos++];
            if (kind==0xda || kind==0xd9) break;
            size_t size=rd_be16(p+pos);
            if (size<2) break;
            if (size>=8 && pos+8<=n && kind>=0xc0 && kind<=0xc2) {
                height=rd_be16(p+pos+3);
                width=rd_be16(p+pos+5);
                break;
            }
            pos+=size;
        }
    }
    if (!width || !height || width>4096 || height>4096 || width*height>12000000) return false;
    if (w) *w=(int)width;
    if (h) *h=(int)height;
    return true;
}

static bool cached(Picture *pic, const char *path, const ZipEntry *entry)
{
    struct stat st;
    if (stat(path,&st) || st.st_size!=entry->size) return false;
    FILE *f = fopen(path,"rb");
    if (!f) return false;
    while (pic->length < entry->size) {
        size_t n=fread(pic->block,1,sizeof(pic->block),f);
        if (!n) break;
        collect(pic,pic->block,n);
    }
    bool ok=!ferror(f) && pic->length==entry->size && pic->crc==entry->crc;
    return !fclose(f) && ok;
}

int zip_image(Zip *z, int entry, const char *dir, char out[RD_PATH], int *width, int *height)
{
    if (entry<0 || (uint32_t)entry>=z->count) return RD_END;
    const ZipEntry *item = z->entries+entry;
    if (!item->size || item->size>RD_IMAGE_BYTES || (item->flags&1) ||
        (item->method!=0 && item->method!=8)) return RD_END;
    const char *name = z->paths.pool+item->name;
    uint32_t name_hash = rd_crc(0,name,strlen(name));
    char target[RD_PATH], part[RD_PATH+8];
    int len=snprintf(target,sizeof(target),"%s/i%08" PRIx32 "%08" PRIx32 "%08" PRIx32 ".img",
                     dir,name_hash,item->size,item->crc);
    if (len<0 || len>=RD_PATH) return RD_RANGE;
    Picture *pic = malloc(sizeof(*pic));
    if (!pic) return RD_MEMORY;
    pic->file=NULL;
    pic->length=pic->crc=0;
    int err = RD_OK;
    if (cached(pic,target,item)) {
        if (!dimensions(pic,width,height)) err=RD_END;
    } else {
        pic->crc=0;
        pic->length=0;
        snprintf(part,sizeof(part),"%s.part",target);
        pic->file=fopen(part,"wb");
        if (!pic->file) err=RD_IO;
        else {
            err=zip_read(z,entry,collect,pic);
            if (fclose(pic->file)) err=RD_IO;
            if (!err && !dimensions(pic,width,height)) err=RD_END;
            if (!err) {
                if (remove(target) && errno!=ENOENT) err=RD_IO;
                if (!err && rename(part,target)) err=RD_IO;
            }
            if (err) remove(part);
        }
    }
    if (!err) strcpy(out,target);
    free(pic);
    return err;
}

// Repeated chapter art can skip parsing a large central directory. Check the
// complete cached file against this edition's size and CRC before reusing it.
static bool previous_image(rd_book_t *b,const RdImage *im,int *iw,int *ih)
{
    if (!*b->last_image || b->last_image_entry!=im->entry) return false;
    Picture *pic=malloc(sizeof(*pic));
    if (!pic) return false;
    pic->file=NULL;
    pic->length=pic->crc=0;
    ZipEntry entry={.size=im->size,.crc=im->crc};
    bool valid=cached(pic,b->last_image,&entry) && dimensions(pic,iw,ih);
    free(pic);
    return valid;
}

static void place(rd_book_t *b,Zip *z,int index,char *path,int *x,int *y,int *w,int *h)
{
    *path=0;
    if ((unsigned)index>=b->index.images || *h<=0) return;
    const RdImage *im=b->images+index;
    int iw,ih;
    if (previous_image(b,im,&iw,&ih)) strcpy(path,b->last_image);
    else {
        if (!z->file) {
            FILE *file=fopen(b->path,"rb");
            if (!file) return;
            if (zip_open(z,file,b->index.size)) {
                zip_free(z);
                fclose(file);
                *z=(Zip){.owner=b};
                return;
            }
        }
        if (im->entry>=z->count || z->entries[im->entry].size!=im->size ||
            z->entries[im->entry].crc!=im->crc) return;
        if (zip_image(z,(int)im->entry,b->dir,path,&iw,&ih)) return;
        strcpy(b->last_image,path);
        b->last_image_entry=im->entry;
    }
    if (im->background==2) return;
    int max_w=*w, max_h=*h;
    if (iw*max_h>ih*max_w) {
        *w=max_w;
        *h=(ih*max_w+iw-1)/iw;
    } else *w=(iw*max_h+ih-1)/ih;
    *x+=(max_w-*w)/2;
    *y+=(max_h-*h)/2;
}

// For a chapter that already has a validated ZIP directory, reuse its file.
void rd_place_page(rd_book_t *b,Zip *z)
{
    RdPage *p=&b->page;
    place(b,z,b->pending_image,p->illustration,&p->image_x,&p->image_y,&p->image_w,&p->image_h);
    place(b,z,b->pending_image2,p->illustration2,&p->image2_x,&p->image2_y,&p->image2_w,&p->image2_h);
}

void rd_illustration(rd_book_t *b)
{
    Zip z={.owner=b};
    rd_place_page(b,&z);
    if (z.file) fclose(z.file);
    zip_free(&z);
}
