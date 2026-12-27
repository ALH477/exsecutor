/* exsecutor: the C face of a library unit (exsc --emitte h). Generated,
 * never hand-edited: one prototype per `publica` function the unit defines,
 * spelled exactly as the unit's own prototype, then the one symbol the unit
 * imports. The host supplies exsrt_abortus; only a trap reaches it.
 * ADR 0020: it RETURNS a verdict (int). A host that cannot return traps as
 * before; a host that can return (the kernel shim) returns -EPERM. Above
 * each prototype, its IR signature: a uint64_t carries
 * the named width in canonical form (a uN zero-extended, an iN sign-extended);
 * a value outside that width is outside the contract, and what the unit does
 * with one is unspecified. docs/design/c-backend.md D1, D5, D9. */
#ifndef EXSECUTOR_FACIES_B0E75DB097065307_H
#define EXSECUTOR_FACIES_B0E75DB097065307_H
#include <stdint.h>

/* (ptr, u64) -> u64 */
uint64_t exs_cape_custodiam(unsigned char *p0, uint64_t p1);
/* (ptr) -> u64 */
uint64_t exs_solve_custodiam(unsigned char *p0);
/* (ptr, ptr, u64, ptr, ptr) -> u64 */
uint64_t exs_para_congressum(unsigned char *p0, unsigned char *p1, uint64_t p2, unsigned char *p3, unsigned char *p4);
/* (ptr, ptr, ptr) -> u64 */
uint64_t exs_iunge_congressum(unsigned char *p0, unsigned char *p1, unsigned char *p2);
/* (ptr) -> u64 */
uint64_t exs_solve_congressum(unsigned char *p0);
/* () -> u64 */
uint64_t exs_applica_probas(void);

int exsrt_abortus(unsigned kind);
#endif
