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
#ifndef EXSECUTOR_FACIES_ACBB039D2B4B23A6_H
#define EXSECUTOR_FACIES_ACBB039D2B4B23A6_H
#include <stdint.h>

/* (u64, u64) -> u64 */
uint64_t exs_tabula_truncos_computa(uint64_t p0, uint64_t p1);
/* (u64, u64, u64, u64) -> u64 */
uint64_t exs_tabula_eligere_locum(uint64_t p0, uint64_t p1, uint64_t p2, uint64_t p3);
/* (ptr, u64) -> u64 */
uint64_t exs_tabula_numera_liberos(unsigned char *p0, uint64_t p1);
/* (ptr, u64) -> u64 */
uint64_t exs_tabula_numera_malos(unsigned char *p0, uint64_t p1);
/* (ptr, u64) -> u64 */
uint64_t exs_tabula_fat_proba(unsigned char *p0, uint64_t p1);
/* (ptr, u64, u64, u64) -> u64 */
uint64_t exs_tabula_catena_proba(unsigned char *p0, uint64_t p1, uint64_t p2, uint64_t p3);

int exsrt_abortus(unsigned kind);
#endif
