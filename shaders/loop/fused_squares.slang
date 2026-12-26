// fused_bytes.slang's linear planes over a stored view, in squares (fused_picture.slang, StoredSquare). A module of their own: on
// Metal a kernel has all of its module's groupshared memory, and theirs beside the 10-bit kernels' is more than there is
// where the validation counts it too (32 KB, of which it takes half).
#define FUSED_SQUARES
#include "fused_bytes.slang"
