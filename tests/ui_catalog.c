// Isolated scratch directory only. No script or image assets are needed.
#include "catalog.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int script_info(const char *path, char out[96]) { (void)path; (void)out; abort(); }
bool raster_valid_image(const char *path) { (void)path; abort(); }

static void write_file(const char *name, const char *data) {
    FILE *fp=fopen(name,"wb");
    assert(fp && fputs(data,fp)>=0 && !fclose(fp));
}

int main(void) {
    char temp[]="ui-shelf.XXXXXX", book[RD_PATH],key[RD_PATH+40];
    assert(mkdtemp(temp));
    Sources s;
    assert(sources_init(&s,temp,NULL));
    assert(path_join(book,temp,"sample.txt"));
    write_file(book,"plain text");
    Catalog *c=catalog_scan(&s);
    assert(c && c->count==1 && !c->book[0].hidden);
    c->book[0].permille=345;
    assert(catalog_shelf(c,-1,true)==RD_RANGE);
    assert(catalog_shelf(c,1,true)==RD_RANGE);
    assert(catalog_shelf(c,0,true)==RD_OK);
    assert(c->book[0].hidden && c->book[0].permille==345);
    catalog_free(c);

    c=catalog_scan(&s);
    assert(c && c->count==1 && c->book[0].hidden);
    assert(catalog_shelf(c,0,false)==RD_OK);
    catalog_free(c);
    c=catalog_scan(&s);
    assert(c && !c->book[0].hidden);
    assert(catalog_shelf(c,0,true)==RD_OK);
    catalog_free(c);

    // Replacing a book under the same filename must not inherit the old marker.
    write_file(book,"new and longer text");
    c=catalog_scan(&s);
    assert(c && !c->book[0].hidden);
    assert(!unlink(book));
    assert(catalog_shelf(c,0,true)==RD_IO && !c->book[0].hidden);
    catalog_free(c);
    for (int i=0;i<2;i++) {
        snprintf(key,sizeof key,"%s/shelf-%016llx.%d",s.cache,(unsigned long long)rd_path_id(book),i);
        assert(!unlink(key));
    }
    assert(!rmdir(s.cache) && !rmdir(temp));
    puts("Shelf markers survive scans, retain progress, and ignore replaced files.");
    return 0;
}
