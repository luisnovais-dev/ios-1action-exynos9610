#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../xnu/files/osfmk/arm64/hakios_ram_banks.h"
#include "../xnuloader/rambanks.h"

/* what the loader claims besides XNU's window (boot-arg ram_banks=1) */
static void
loader_carve(void)
{
    struct ram_range out[RAM_EXTRA_MAX];
    /* skipped: one in the middle, one at the start of a block, one reaching past its end, one of size 0 */
    const struct ram_range skip[] = {
        { 0xDA000000, 0x00600000 }, { 0x80000000, 0x00100000 }, { 0xEC000000, 0x08000000 }, { 0x90000000, 0 } };
    int n = 0;

    assert(ram_extra_add(out, &n, 0x80000000, 0xBC800000, skip, 4) == 0);
    assert(n == 1 && out[0].base == 0x80200000 && out[0].size == 0x3C600000);
    n = 0;
    assert(ram_extra_add(out, &n, 0xD0000000, 0xF0000000, skip, 4) == 0);
    assert(n == 2 && out[0].base == 0xD0000000 && out[0].size == 0x0A000000);
    assert(out[1].base == 0xDA600000 && out[1].size == 0x11A00000);
    n = 0;                                      /* too small, and unaligned edges rounded inwards */
    assert(ram_extra_add(out, &n, 0x80100000, 0x81F00000, skip, 4) == 0 && n == 0);
    n = RAM_EXTRA_MAX;                          /* a full list says what it left out */
    assert(ram_extra_add(out, &n, 0x40000000, 0x50000000, skip, 4) == 0x10000000);
}

int main(void)
{
    struct hakios_ram_banks table;
    loader_carve();
    assert(hakios_ram_banks_init(&table, 14) == HAKIOS_RAM_OK);
    /* S9+ high DRAM addresses; split adjacent firmware descriptors coalesce. */
    assert(hakios_ram_bank_add(&table, UINT64_C(0x880000000), UINT64_C(0x80000000)) == HAKIOS_RAM_OK);
    assert(hakios_ram_bank_add(&table, UINT64_C(0x900000000), UINT64_C(0x80000000)) == HAKIOS_RAM_OK);
    assert(table.count == 1 && table.total_pages == 262144);
    /* Synthetic claimed low spans, not permission to use these addresses on hardware. */
    assert(hakios_ram_bank_add(&table, UINT64_C(0x80004000), UINT64_C(0x100000)) == HAKIOS_RAM_OK);
    assert(hakios_ram_bank_add(&table, UINT64_C(0xc0080000), UINT64_C(0x200000)) == HAKIOS_RAM_OK);
    assert(table.count == 3 && table.total_pages == 262336);
    uint64_t value = 123, address = 0;
    assert(!hakios_ram_pa_index(&table, UINT64_C(0x100000000), &value) && value == 123);
    assert(!hakios_ram_pa_index(&table, UINT64_C(0x80000000), &value));
    assert(!hakios_ram_pa_index(&table, UINT64_C(0x980000000), &value));
    assert(!hakios_ram_index_pa(&table, table.total_pages, &address));
    assert(hakios_ram_contiguous_bytes(&table, UINT64_C(0x97ffffff0)) == 16);
    assert(hakios_ram_contiguous_bytes(&table, UINT64_C(0x100000000)) == 0);
    /* Every page, including both sides of each discontinuity, has one inverse. */
    for (uint64_t i = 0; i < table.total_pages; ++i) {
        assert(hakios_ram_index_pa(&table, i, &address));
        assert(hakios_ram_pa_index(&table, address, &value) && value == i);
        assert(hakios_ram_pa_index(&table, address + 16383, &value) && value == i);
    }
    struct hakios_ram_banks saved = table;
    assert(hakios_ram_bank_add(&table, UINT64_C(0x880004000), 16384) == HAKIOS_RAM_OVERLAP);
    assert(memcmp(&saved, &table, sizeof(table)) == 0);
    assert(hakios_ram_bank_add(&table, UINT64_C(0xffffffffffffc000), 16384) == HAKIOS_RAM_OVERFLOW);
    assert(hakios_ram_bank_add(&table, 1, 16384) == HAKIOS_RAM_INVALID);
    assert(hakios_ram_bank_add(&table, 0, 0) == HAKIOS_RAM_INVALID);
    assert(memcmp(&saved, &table, sizeof(table)) == 0);
    assert(hakios_ram_banks_init(&table, 12) == HAKIOS_RAM_OK);
    for (uint32_t i = 0; i < HAKIOS_RAM_BANK_MAX; ++i)
        assert(hakios_ram_bank_add(&table, (uint64_t)i * 8192, 4096) == HAKIOS_RAM_OK);
    assert(hakios_ram_bank_add(&table, UINT64_C(0x1000000), 4096) == HAKIOS_RAM_FULL);
    /* Full descriptor storage may still coalesce a physically adjacent final span. */
    assert(hakios_ram_bank_add(&table, (HAKIOS_RAM_BANK_MAX - 1) * 8192 + 4096, 4096) == HAKIOS_RAM_OK);
    assert(table.total_pages == HAKIOS_RAM_BANK_MAX + 1);
    assert(hakios_ram_banks_init(&table, 14) == HAKIOS_RAM_OK);
    assert(hakios_ram_bank_add_mode(&table, UINT64_C(0x880000000), UINT64_C(0x100000), 0) == HAKIOS_RAM_OK);
    assert(hakios_ram_bank_add_mode(&table, UINT64_C(0x880100000), UINT64_C(0x100000), 0) == HAKIOS_RAM_OK);
    assert(table.count == 2 && table.bank[0].pages == 64 && table.bank[1].first_index == 64);
    puts("RAM bank model PASS: sparse inverses, physical gaps, overflow, overlap, capacity, adjacency");
    return 0;
}
