#ifndef PD_PHYSFS_STUB_H
#define PD_PHYSFS_STUB_H

// PhysFS is not part of the Playdate port: an always-empty search path.

static inline char **PHYSFS_getSearchPath(void)
{
	static char *empty[1] = { 0 };
	return empty;
}

static inline int PHYSFS_unmount(const char *oldDir)
{
	(void)oldDir;
	return 1;
}

static inline void PHYSFS_freeList(void *listVar)
{
	(void)listVar;
}

#endif
