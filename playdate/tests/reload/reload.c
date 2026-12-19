#include <dlfcn.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int mapped(const char *path)
{
	FILE *f = fopen("/proc/self/maps", "r");
	char line[PATH_MAX + 128];
	int hit = 0;
	if (!f)
		return -1;
	while (fgets(line, sizeof line, f))
		if (strstr(line, path))
			hit = 1;
	fclose(f);
	return hit;
}

// Loads and closes the library as a Simulator reset does: dlclose, then dlopen with RTLD_NOW
int main(int argc, char **argv)
{
	char path[PATH_MAX];
	if (argc != 2 || !realpath(argv[1], path)) {
		fprintf(stderr, "usage: reload <pdex.so>\n");
		return 2;
	}
	for (int round = 1; round <= 2; round++) {
		void *lib = dlopen(path, RTLD_NOW);
		if (!lib) {
			fprintf(stderr, "reload: %s\n", dlerror());
			return 2;
		}
		if (!dlsym(lib, "eventHandler")) {
			fprintf(stderr, "reload: no eventHandler in %s\n", path);
			return 2;
		}
		dlclose(lib);
		if (mapped(path) != 0) {
			fprintf(stderr, "reload: FAIL: %s is still mapped after dlclose (round %d).\n"
				"A Simulator reset would get the old image back, with the game's state\n"
				"left as it was at exit, and hang after \"Loading C API Library\".\n"
				"Usual cause: GNU unique symbols (readelf -Ws | grep UNIQUE); the\n"
				"simulator build needs -fno-gnu-unique.\n", path, round);
			return 1;
		}
	}
	printf("reload: ok, library unloads on dlclose\n");
	return 0;
}
