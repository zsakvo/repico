// Compare the same FreeType release with its default and firmware module lists.
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MODULE_H
#include FT_COLOR_H
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

static uint64_t checksum;
static size_t rendered;

static void frame(FT_Face face, FT_UInt index, int mode)
{
    const int flags[] = {FT_LOAD_DEFAULT, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP,
                         FT_LOAD_FORCE_AUTOHINT, FT_LOAD_TARGET_MONO};
    assert(!FT_Load_Glyph(face,index,flags[mode]));
    assert(!FT_Render_Glyph(face->glyph,mode==3 ? FT_RENDER_MODE_MONO : FT_RENDER_MODE_NORMAL));
    FT_Bitmap b=face->glyph->bitmap;
    ++rendered;
    checksum=checksum*31+face->glyph->advance.x;
    checksum=checksum*31+b.width;
    checksum=checksum*31+b.rows;
    checksum=checksum*31+b.pixel_mode;
    assert(b.pitch>=0);
    for (size_t i=0; i<(size_t)b.rows*b.pitch; ++i) checksum=checksum*31+b.buffer[i];
}

static void strike(FT_Library lib, const char *path)
{
    FT_Face bitmap;
    assert(!FT_New_Face(lib,path,0,&bitmap) && bitmap->num_fixed_sizes==1);
    assert(!FT_Set_Pixel_Sizes(bitmap,0,13));
    assert(!FT_Load_Char(bitmap,'0',FT_LOAD_DEFAULT));
    assert(bitmap->glyph->format==FT_GLYPH_FORMAT_BITMAP);
    FT_Bitmap b=bitmap->glyph->bitmap;
    assert(b.width==8 && b.rows==8 && b.buffer[0]==0x7e);
    FT_Done_Face(bitmap);
}

static void layers(FT_Library lib, const char *path)
{
    FT_Face color;
    assert(!FT_New_Face(lib,path,0,&color) && FT_HAS_COLOR(color) && FT_HAS_SVG(color));
    assert(!FT_Set_Pixel_Sizes(color,0,32));
    FT_LayerIterator it={0};
    FT_UInt layer,ci;
    assert(FT_Get_Color_Glyph_Layer(color,FT_Get_Char_Index(color,'1'),&layer,&ci,&it));
    assert(ci==0 && layer==FT_Get_Char_Index(color,'2'));
    assert(!FT_Load_Char(color,'3',FT_LOAD_COLOR) && color->glyph->format==FT_GLYPH_FORMAT_SVG);
    FT_Done_Face(color);
}

int main(int argc, char **argv)
{
    assert(argc==10);
    FT_Library lib;
    assert(!FT_Init_FreeType(&lib));
    assert(!!FT_Get_Module(lib,"type1")==!atoi(argv[1]));
    strike(lib,argv[2]);
    layers(lib,argv[3]);
    puts("SFNT strike, COLR/CPAL layer and SVG glyph loading verified");
    for (int i=4; i<argc; ++i) {
        int faces=1;
        for (int j=0; j<faces; ++j) {
            FT_Face face;
            assert(!FT_New_Face(lib,argv[i],j,&face));
            faces=face->num_faces;
            if (i==7) assert(faces==2);
            for (unsigned sz=13; sz<=80; sz+=19) {
                assert(!FT_Set_Pixel_Sizes(face,0,sz));
                unsigned step=face->num_glyphs>1000 ? 13 : 1;
                for (unsigned g=1; g<face->num_glyphs; g+=step)
                    for (int m=0; m<4; ++m) frame(face,g,m);
            }
            printf("%s [%d], %zu cumulative glyphs, %016llx\n",
                   argv[i],j,rendered,(unsigned long long)checksum);
            FT_Done_Face(face);
        }
    }
    FT_Done_FreeType(lib);
}
