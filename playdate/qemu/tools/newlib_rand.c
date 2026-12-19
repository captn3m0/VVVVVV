// LD_PRELOAD shim for native runs: newlib's rand/srand (a 64-bit LCG), so native and ARM frames share one random sequence
#include <stdint.h>

static uint64_t next_ = 1;

void srand(unsigned seed) { next_ = seed; }

int rand(void)
{
	next_ = next_ * 6364136223846793005ULL + 1;
	return (int)((next_ >> 32) & 0x7fffffff);
}
