/*
===========================================================================
This file is part of the port of Star Trek: Voyager -- Elite Force II, whose
engine descends from id Tech 3 through OpenMoHAA.

It is free software; you can redistribute it and/or modify it under the terms of
the GNU General Public License as published by the Free Software Foundation;
either version 2 of the License, or (at your option) any later version.

It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
PURPOSE.  See the GNU General Public License, COPYING.txt at the repository
root, for more details.
===========================================================================
*/
// SPDX-License-Identifier: GPL-2.0-or-later
// Modified 2026-10-04 for this port; the changes are listed in PROVENANCE.tsv.
#ifndef __QJOBS_WORKERS_H__
#define __QJOBS_WORKERS_H__

/* The array the pool is declared with, never the size the rule hands out. */
#define JOBPOOL_MAX_WORKERS			64

/* one rule for every machine: the frame's own threads are reserved first and every core left is a worker, nothing hardcoded -- the critical (renderer) and
   non-critical (client) pools are separate modules' pools and split the headroom instead of oversubscribing the machine when a load runs both. */
static inline void JobPool_SplitWorkersRule( int coreCount, int isAndroid,
											 int requested, int critical,
											 int *outWorkers )
{
	int share;

	(void)isAndroid;

	if ( !outWorkers ) {
		return;
	}

	/* Critical renderer pool (vkjob) runs parallel vertex/skinning/lighting/pack
	   ranges inside the frame budget, while non-critical (cljob) only runs during
	   cinematics/loads.  Reserve 2 cores for the main game thread + SMP backend
	   producer (which also executes chunks itself) so a 4-core Pi 5 gets 2
	   dedicated vkjob workers instead of oversubscribing all 4 cores with spinning
	   threads, while 8/16-core desktops scale up to 6/14 workers. */
	if ( coreCount <= 1 ) {
		share = 0;
	} else if ( critical ) {
		share = coreCount - 2;
		if ( share < 1 ) {
			share = 1;
		}
	} else {
		share = coreCount / 2;
		if ( share < 1 ) {
			share = 1;
		}
	}

	if ( requested == 0 ) {
		share = 0;
	} else if ( requested > 0 ) {
		share = requested;
	}

	if ( share > JOBPOOL_MAX_WORKERS ) {
		share = JOBPOOL_MAX_WORKERS;
	}
	if ( share < 0 ) {
		share = 0;
	}

	*outWorkers = share;
}

#endif 
