/*
 * hfs_filesystem.h
 * Reconstructed from :Mac OS Folder:System Libraries:HFSFileSystem
 * Original Apple build tree: 10 source files (:Modules:*, :Requests:*)
 * PEF size: 156,800 B (code 140,156 B, data 14,652 B), 2 exports, 240 functions.
 */
#ifndef COPLAND_HFS_FILESYSTEM_H
#define COPLAND_HFS_FILESYSTEM_H

#include "copland_m3_types.h"

typedef struct FSAgentRequest {
    uint32_t selector;
    void    *volumeCB;
    void    *objectCB;
    void    *forkCB;
    void    *paramBlock;
} FSAgentRequest;

/* Sole 2 exported entry points of HFSFileSystem plug-in agent */
OSStatus InitHFSAgent(void *agentInitInfo);
OSStatus FSHFSAgentEntry(FSAgentRequest *request);

/*
 * Verified P1 Production Patch (sec0 + 0x010c38 in CatalogReplaceRecordInternal):
 *   Original: 0x40820014 (bne +0x14) -> falls through to LLDebugStr
 *             "CatalogReplaceRecordInternal: invalid catalog entry!"
 *   Patched : 0x48000014 (b   +0x14) -> bypasses spurious D11E4 debug assert
 *             on valid HFS catalog record replacement during boot.
 */
#define kHFS_P1_Patch_Sec0Offset 0x010C38U
#define kHFS_P1_Orig_Instruction 0x40820014U
#define kHFS_P1_Patched_Instr    0x48000014U

#endif /* COPLAND_HFS_FILESYSTEM_H */
