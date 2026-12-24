/* pdm_input_patch.h - gives D11E4's "AwacsPlugIn" (Power Mac 7100) a weak call to our sound input library. */
#ifndef COPLANDHOST_GOLDEN_PDM_INPUT_PATCH_H
#define COPLANDHOST_GOLDEN_PDM_INPUT_PATCH_H

#include <stddef.h>
#include <stdint.h>

#include "coplandhost/buf.h"

#define PDM_PLUGIN_SHA256 "3667f459ebf56c290e55cc486ee433eabcfec6ccabcf1dfacde4849ea2ddb943"
#define PDM_INPUT_LIBRARY "AwacsPDMInput" /* library and routine have the same name */

/* The three places (code offsets) and the instruction each held. */
#define PDM_SITE_INIT_END   0x0AA0u /* li r3,0 */
#define PDM_SITE_SET_START  0x12C4u /* lwz r3,88(r1) */
#define PDM_SITE_SET_END    0x14D4u /* addi r1,r1,64 */

/* pef: D11E4's plug-in (dies on anything else). out: the patched container, initialized by the call.
 * slot: the weak import's offset from the plug-in's TOC; code_end: where the added code starts. */
void ch_pdm_input_patch(const uint8_t *pef, size_t len, ch_buf *out, int32_t *slot, uint32_t *code_end);

#endif
