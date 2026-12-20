/* Host test harness for src/radio/rds.c: raw FM samples (int32, little-endian) from a file, 512 at a time through
 * the interrupt half, the main-loop half after each block (as the radio does every 10 ms, more often here), then
 * what was decoded. Run by tests/rds_host.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "radio/rds.h"

int main(int argc, char **argv)
{
	static int32_t blk[512];
	FILE *f;
	unsigned long nblk = 0, first_sync = 0;

	if (argc < 3) {
		fprintf(stderr, "usage: rds_host samples.bin fs\n");
		return 2;
	}
	f = fopen(argv[1], "rb");
	if (!f)
		return 2;
	RDS_Reset((uint32_t)strtoul(argv[2], 0, 10));
	static char seen_ps[9], seen_rt[65], seen_ptyn[9];
	static unsigned seen_pty, seen_flags;  /* each change of the texts is printed, for what was on screen */
	while (fread(blk, sizeof blk[0], 512, f) == 512) {
		RDS_FeBlock(blk, 512);
		RDS_Poll();
		nblk++;
		{
			const RdsInfo_t *n = RDS_Info();
			if (strcmp(n->ps, seen_ps)) { strcpy(seen_ps, n->ps); printf("~ps [%s]\n", n->ps); }
			if (strcmp(n->rt, seen_rt)) { strcpy(seen_rt, n->rt); printf("~rt [%s]\n", n->rt); }
			if (strcmp(n->ptyn, seen_ptyn)) { strcpy(seen_ptyn, n->ptyn); printf("~ptyn [%s]\n", n->ptyn); }
			if (n->pty != seen_pty) { seen_pty = n->pty; printf("~pty [%u]\n", n->pty); }
			if ((unsigned)(n->tp | n->ta << 1 | n->ms << 2) != seen_flags) {
				seen_flags = (unsigned)(n->tp | n->ta << 1 | n->ms << 2);
				printf("~flags [%u%u%u]\n", n->tp, n->ta, n->ms);
			}
		}
		if (!first_sync && RDS_Info()->sync)
			first_sync = nblk;
	}
	fclose(f);
	const RdsInfo_t *r = RDS_Info();
	printf("pilot %d sync %d first_sync_block %lu pi %04X groups %u ok %u bad %u\n", r->pilot, r->sync, first_sync,
	       r->pi, (unsigned)r->groups, (unsigned)r->blocks_ok, (unsigned)r->blocks_bad);
	printf("sync_lost %u\n", (unsigned)r->sync_lost);
	printf("ps [%s]\n", r->ps);
	printf("rt [%s]\n", r->rt);
	printf("ct %04u-%02u-%02u %02u:%02u off %d\n", r->ct_year, r->ct_month, r->ct_day, r->ct_hour, r->ct_min,
	       r->ct_offset);
	printf("pty %u %s tp %d ms %d ta %d di %u\n", r->pty, RDS_PtyName(r->pty), r->tp, r->ms, r->ta, r->di);
	printf("ptyn [%s]\n", r->ptyn);
	printf("af");                        /* sorted: the order they were confirmed in depends on the noise */
	for (unsigned c = 1; c <= 204u; c++)
		for (unsigned i = 0; i < r->naf; i++)
			if (r->af[i] == c)
				printf(" %u", c);
	printf(" \ngroups seen %04X\n", r->group_seen);
	printf("states ct %u ptyn %u af %u good_s %u\n", r->ct_state, r->ptyn_state, r->af_state, r->good_s);
	char cs[5];
	RDS_CallSign(r->pi, cs);
	printf("call %s\n", cs);
	return 0;
}
