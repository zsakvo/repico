#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SYNTHESIS_H
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
int main(int argc,char**argv){
    FT_Library lib;FT_Face faces[2];
    assert(argc==3 && !FT_Init_FreeType(&lib));
    for(int i=0;i<2;i++)assert(!FT_New_Face(lib,argv[i+1],0,&faces[i]));
    assert(faces[0]->num_glyphs==faces[1]->num_glyphs);
    int count=0,errors=0;
    int sizes[]={22,28,31,40,64,120};
    for(unsigned s=0;s<sizeof(sizes)/sizeof(*sizes);s++){
        for(int i=0;i<2;i++)assert(!FT_Set_Pixel_Sizes(faces[i],0,sizes[s]));
        FT_UInt gid;
        for(FT_ULong c=FT_Get_First_Char(faces[0],&gid);gid;c=FT_Get_Next_Char(faces[0],c,&gid)){
            assert(FT_Get_Char_Index(faces[1],c));
            for(int b=0;b<=1;b++){
                for(int i=0;i<2;i++){
                    assert(!FT_Load_Char(faces[i],c,FT_LOAD_NO_HINTING|FT_LOAD_NO_BITMAP));
                    if(b)FT_GlyphSlot_Embolden(faces[i]->glyph);
                    assert(!FT_Render_Glyph(faces[i]->glyph,FT_RENDER_MODE_NORMAL));
                }
                FT_GlyphSlot a=faces[0]->glyph,d=faces[1]->glyph;
                int n=a->bitmap.rows*a->bitmap.pitch;
                if(a->advance.x!=d->advance.x||a->bitmap_left!=d->bitmap_left||a->bitmap_top!=d->bitmap_top||a->bitmap.width!=d->bitmap.width||a->bitmap.pitch!=d->bitmap.pitch||a->bitmap.rows!=d->bitmap.rows||(n&&memcmp(a->bitmap.buffer,d->bitmap.buffer,n))){
                    if(errors++<6)printf("Mismatch U+%04lX size %d bold %d\n",c,sizes[s],b);
                }
                count++;
            }
        }
    }
    printf("tested %d, mismatches %d\n",count,errors);
    FT_Done_FreeType(lib);return errors!=0;
}
