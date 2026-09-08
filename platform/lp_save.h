//
// Shanghai: Triple Threat for the Casio Loopy
//
// Battery-backed save RAM.
//

#ifndef __LP_SAVE_H__
#define __LP_SAVE_H__

#include <stdint.h>

// Fixed block offsets within SRAM.
#define LP_SAVE_OFF_PROGRESS 0x0000
// Its own block rather than more fields on the progress one: LP_SaveRead
// checks the stored length, so growing that struct would throw away
// every save already written.
#define LP_SAVE_OFF_VSTALLY 0x0040
// The CHALLENGE RECORD ($0B58 bubbles, $0B5A/$0B5C score), its own
// block for the same reason.
#define LP_SAVE_OFF_CHALLENGE 0x0080

// Returns 0 (dst untouched) unless a block of exactly this length was
// previously written at this offset.
int LP_SaveRead(uint32_t offset, void *dst, uint16_t len);
void LP_SaveWrite(uint32_t offset, const void *src, uint16_t len);

#endif
