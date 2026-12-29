// Shared by the Store window, console, offline installer and package tests.
#ifndef NATIVE_PACKAGE_LIST_H
#define NATIVE_PACKAGE_LIST_H
enum { STORE_AUDIO=2, STORE_FILTER=3, STORE_COUNT=4 };
static const char *const store_ids[STORE_COUNT]={"elapsed","counter","alc255","hdafilter"};
static const char *const store_titles[STORE_COUNT]={"Elapsed","Counter","Dell ALC255 audio profile","HDA preview filter"};
#endif
