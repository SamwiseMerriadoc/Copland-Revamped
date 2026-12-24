/*
 * hi_prereq.h -- include before the HI headers (HIControls, HIWindows, HIObjects) in a program that also
 * uses the classic Toolbox. Apple's HI headers name three Apple event types that Apple's headers declare
 * only for programs built for Mac OS 8 alone, and such a build has no classic window calls.
 */
#ifndef SDK_HI_PREREQ_H
#define SDK_HI_PREREQ_H

typedef struct OpaqueAESubDesc AESubDesc;
typedef struct OpaqueAEHandlerTableRef *AEHandlerTableRef;
typedef struct OpaqueAEDispatcherRef *AEDispatcherRef;

#endif /* SDK_HI_PREREQ_H */
