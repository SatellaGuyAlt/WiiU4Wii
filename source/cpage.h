// CPAGE 3: a compressor for 4 KB pages of Broadway memory.
//
// Everything is in 32-bit words, so a page takes about half the steps of
// version 1, which worked in halfwords. The stream is groups of a flag word
// followed by the data of its tokens. A flag word holds eight 4-bit tags, first
// token on top.
// A tag says how both halves of one word are stored:
//   R  2 bytes as they are
//   S  1 byte, sign-extended
//   D  1 byte, difference to the same half of the word before
//   P  nothing, the half is zero
//   tag  0 RR   1 RS   2 RD   3 RP   4 SR   5 SS   6 SD   7 SP   8 DR   9 DS
//       10 DD  12 PR  13 PS  14 PD
//   tag 11  match: 2 bytes, length-1 in 6 bits, distance in words in 10 bits;
//           length field 63: 2 more bytes, words beyond 64. Distance 0: end of page
//   tag 15  nothing: one word, from the distance of the last match
// The unpacker turns a tag into the address of its handler and has the next one in
// LR before it handles the data of this one; bdnzlr then counts the token and jumps.
// Both ways are assembly on the console; cpage.c is the same thing for a PC.
#pragma once
#include <stdint.h>
#define CPAGE_SIZE 4096
#define CPAGE_BOUND (CPAGE_SIZE + 160)             // room dst must have
#ifdef __cplusplus
extern "C" {
#endif
// Compressed size, or 0 when the page would not get below `limit` bytes
// (keep it as it is). page must be aligned to a cache line. hash: 1024 halfwords of scratch, aligned likewise.
uint32_t cpage_pack(const void *page, void *dst, uint32_t limit, uint16_t *hash);
// Returns the end of the unpacked page. src may be read up to 7 bytes past its end.
void *cpage_unpack(const void *src, void *page);
#ifdef __cplusplus
}
#endif
