#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <ftw.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "hostpd.h"

#define MAX_OPEN 64

struct SDF {
	FILE *f;
	bool canread, canwrite;
	int pending;
};

static char errbuf[300];
static int nopen;
static bool escaped;

static void set_err(const char *what, const char *path)
{
	snprintf(errbuf, sizeof errbuf, "%s: %s", path ? path : "", what);
}

static bool inside(const char *root, const char *path)
{
	char rr[PATH_MAX];
	size_t n;
	if (!realpath(root, rr))
		return false;
	n = strlen(rr);
	return !strncmp(path, rr, n) && (path[n] == '/' || path[n] == 0);
}

// Joins root and rel, refusing ".." components and symlinks that leave root.
static int build(const char *root, const char *rel, char *out, size_t cap)
{
	const char *p = rel ? rel : "";
	escaped = false;
	while (*p == '/')
		p++;
	for (const char *c = p; *c;) {
		const char *e = strchr(c, '/');
		size_t len = e ? (size_t)(e - c) : strlen(c);
		if (len == 2 && c[0] == '.' && c[1] == '.') {
			escaped = true;
			set_err("path escapes the sandbox", rel);
			return -1;
		}
		c += len + (e ? 1 : 0);
	}
	if (snprintf(out, cap, "%s/%s", root, p) >= (int)cap) {
		set_err("path too long", rel);
		return -1;
	}
	for (size_t n = strlen(out); n > 1 && out[n - 1] == '/'; n--)
		out[n - 1] = 0;
	char probe[PATH_MAX], real[PATH_MAX];
	snprintf(probe, sizeof probe, "%s", out);
	while (!realpath(probe, real)) {
		char *s = strrchr(probe, '/');
		if (!s || s == probe)
			break;
		*s = 0;
	}
	if (!inside(root, real)) {
		escaped = true;
		set_err("path escapes the sandbox", rel);
		return -1;
	}
	return 0;
}

static bool exists(const char *path, struct stat *st)
{
	struct stat tmp;
	return stat(path, st ? st : &tmp) == 0;
}

// Data folder first, then bundle; used by stat and listfiles.
static int find_any(const char *rel, char *out, size_t cap)
{
	if (build(hp.data, rel, out, cap) == 0 && exists(out, NULL))
		return 0;
	if (build(hp.pdx, rel, out, cap) == 0 && exists(out, NULL))
		return 0;
	if (!escaped)
		set_err("No such file or directory", rel);
	return -1;
}

const char *hp_file_resolve_bundle(const char *rel, char *out, size_t cap)
{
	if (build(hp.pdx, rel, out, cap) == 0 && exists(out, NULL))
		return out;
	return NULL;
}

static const char *f_geterr(void) { return errbuf; }

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static int collect(const char *dir, char ***names, int *n, int *cap, int hidden)
{
	DIR *d = opendir(dir);
	if (!d)
		return -1;
	struct dirent *e;
	while ((e = readdir(d))) {
		char full[PATH_MAX + 300];
		struct stat st;
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || (!hidden && e->d_name[0] == '.'))
			continue;
		snprintf(full, sizeof full, "%s/%s", dir, e->d_name);
		bool isdir = stat(full, &st) == 0 && S_ISDIR(st.st_mode);
		char *name;
		if (asprintf(&name, "%s%s", e->d_name, isdir ? "/" : "") < 0)
			continue;
		bool dup = false;
		for (int i = 0; i < *n; i++)
			dup |= !strcmp((*names)[i], name);
		if (dup) {
			free(name);
			continue;
		}
		if (*n == *cap) {
			*cap = *cap ? *cap * 2 : 32;
			*names = realloc(*names, *cap * sizeof(char *));
		}
		(*names)[(*n)++] = name;
	}
	closedir(d);
	return 0;
}

static int f_listfiles(const char *path, void (*cb)(const char *, void *), void *ud, int hidden)
{
	char full[PATH_MAX];
	char **names = NULL;
	int n = 0, cap = 0, found = 0;
	if (build(hp.data, path, full, sizeof full) == 0 && collect(full, &names, &n, &cap, hidden) == 0)
		found = 1;
	if (build(hp.pdx, path, full, sizeof full) == 0 && collect(full, &names, &n, &cap, hidden) == 0)
		found = 1;
	if (!found) {
		set_err("No such directory", path);
		return -1;
	}
	qsort(names, n, sizeof(char *), cmp_str);
	for (int i = 0; i < n; i++) {
		cb(names[i], ud);
		free(names[i]);
	}
	free(names);
	return 0;
}

static int f_stat(const char *path, FileStat *out)
{
	char full[PATH_MAX];
	struct stat st;
	if (find_any(path, full, sizeof full) || stat(full, &st))
		return -1;
	struct tm tm;
	gmtime_r(&st.st_mtime, &tm);
	*out = (FileStat){ S_ISDIR(st.st_mode), S_ISDIR(st.st_mode) ? 0 : (unsigned)st.st_size, tm.tm_year + 1900,
		tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec };
	return 0;
}

static int f_mkdir(const char *path)
{
	char full[PATH_MAX];
	struct stat st;
	if (build(hp.data, path, full, sizeof full))
		return -1;
	if (exists(full, &st) && S_ISDIR(st.st_mode))
		return 0;
	if (mkdir(full, 0755)) {
		set_err(strerror(errno), path);
		return -1;
	}
	return 0;
}

static int rm_cb(const char *p, const struct stat *sb, int flag, struct FTW *w)
{
	(void)sb; (void)flag; (void)w;
	return remove(p);
}

static int f_unlink(const char *path, int recursive)
{
	char full[PATH_MAX];
	struct stat st;
	if (build(hp.data, path, full, sizeof full))
		return -1;
	if (!*path || !strcmp(path, "/") || lstat(full, &st)) {
		set_err("No such file or directory", path);
		return -1;
	}
	int r = (recursive && S_ISDIR(st.st_mode)) ? nftw(full, rm_cb, 16, FTW_DEPTH | FTW_PHYS) : remove(full);
	if (r) {
		set_err(strerror(errno), path);
		return -1;
	}
	return 0;
}

static int f_rename(const char *from, const char *to)
{
	char a[PATH_MAX], b[PATH_MAX];
	if (build(hp.data, from, a, sizeof a) || build(hp.data, to, b, sizeof b))
		return -1;
	if (rename(a, b)) {
		set_err(strerror(errno), from);
		return -1;
	}
	return 0;
}

static SDFile *f_open(const char *name, FileOptions mode)
{
	char full[PATH_MAX];
	struct stat st;
	const char *fm = NULL;
	if (nopen >= MAX_OPEN) {
		set_err("too many open files", name);
		return NULL;
	}
	if (mode & (kFileWrite | kFileAppend)) {
		if (build(hp.data, name, full, sizeof full))
			return NULL;
		fm = (mode & kFileAppend) ? "ab" : "wb";
	} else if (mode & (kFileRead | kFileReadData)) {
		int ok = -1;
		if ((mode & kFileReadData) && build(hp.data, name, full, sizeof full) == 0 && exists(full, NULL))
			ok = 0;
		if (ok && (mode & kFileRead) && build(hp.pdx, name, full, sizeof full) == 0 && exists(full, NULL))
			ok = 0;
		if (ok) {
			if (!escaped)
				set_err("No such file or directory", name);
			return NULL;
		}
		fm = "rb";
		if (exists(full, &st) && S_ISDIR(st.st_mode)) {
			set_err("Is a directory", name);
			return NULL;
		}
	} else {
		set_err("invalid open mode", name);
		return NULL;
	}
	FILE *f = fopen(full, fm);
	if (!f) {
		set_err(strerror(errno), name);
		return NULL;
	}
	struct SDF *s = calloc(1, sizeof *s);
	s->f = f;
	s->canread = fm[0] == 'r';
	s->canwrite = !s->canread;
	nopen++;
	return s;
}

static int f_close(SDFile *h)
{
	struct SDF *s = h;
	if (!s)
		return -1;
	int r = fclose(s->f);
	free(s);
	nopen--;
	return r ? -1 : 0;
}

static int f_read(SDFile *h, void *buf, unsigned len)
{
	struct SDF *s = h;
	if (!s || !s->canread) {
		set_err("file not opened for reading", "");
		return -1;
	}
	size_t n = fread(buf, 1, len, s->f);
	if (n < len && ferror(s->f)) {
		set_err(strerror(errno), "read");
		return -1;
	}
	return (int)n;
}

static int f_write(SDFile *h, const void *buf, unsigned len)
{
	struct SDF *s = h;
	if (!s || !s->canwrite) {
		set_err("file not opened for writing", "");
		return -1;
	}
	size_t n = fwrite(buf, 1, len, s->f);
	if (n < len) {
		set_err(strerror(errno), "write");
		return -1;
	}
	s->pending += (int)n;
	return (int)n;
}

static int f_flush(SDFile *h)
{
	struct SDF *s = h;
	if (!s || fflush(s->f))
		return -1;
	int n = s->pending;
	s->pending = 0;
	return n;
}

static int f_tell(SDFile *h)
{
	struct SDF *s = h;
	return s ? (int)ftell(s->f) : -1;
}

static int f_seek(SDFile *h, int pos, int whence)
{
	struct SDF *s = h;
	if (!s || fseek(s->f, pos, whence)) {
		set_err("seek failed", "");
		return -1;
	}
	return 0;
}

void hp_file_setup(struct playdate_file *f)
{
	mkdir(hp.data, 0755);
	*f = (struct playdate_file){ .geterr = f_geterr, .listfiles = f_listfiles, .stat = f_stat, .mkdir = f_mkdir,
		.unlink = f_unlink, .rename = f_rename, .open = f_open, .close = f_close, .read = f_read,
		.write = f_write, .flush = f_flush, .tell = f_tell, .seek = f_seek };
}
