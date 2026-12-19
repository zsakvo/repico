#include "runtime.h"
#include <assert.h>
#include <stdio.h>
#include <time.h>

static double micros(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec*1e6+t.tv_nsec/1e3;
}

int main(int argc, char **argv)
{
    assert(argc>1);
    for (int i=0; i<101; ++i) {
        Script *s = NULL;
        double start = micros();
        int err = script_open(&s,argv[1]);
        double elapsed = micros()-start;
        if (err) return 1;
        printf("%.3f\n",elapsed);
        script_close(s);
    }
}
