// Signed NCATv3 always has four rows. The optional system component is
// distributed with Native itself and never extends the signed wire format.
#ifndef NATIVE_PACKAGE_LIST_H
#define NATIVE_PACKAGE_LIST_H
#include "source.h"
enum { STORE_AUDIO=2, STORE_FILTER=3, STORE_COUNT=4, STORE_TINYCC=STORE_COUNT,
#ifdef NATIVE_TINYCC
       STORE_ROWS=STORE_COUNT+1
#else
       STORE_ROWS=STORE_COUNT
#endif
};
static const char *const store_ids[]={"elapsed","counter","alc255","hdafilter","tinycc"};
static const char *const store_titles[]={"Elapsed","Counter","Dell ALC255 audio profile","HDA preview filter","TinyCC"};
#endif
