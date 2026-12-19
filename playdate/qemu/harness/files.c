#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "semi.h"
#include "playghost.h"

#define PATHMAX 256
#define MAX_OPEN 64

typedef struct Ent {
	char *path;
	uint32_t size;
	uint8_t isdir;
	uint8_t live;
} Ent;

typedef struct Layer {
	Ent *e;
	int n, cap;
} Layer;

struct SDF {
	int h;
	uint8_t canread, canwrite;
	int pending, pos;
	uint32_t size;
	char path[PATHMAX];
};

extern void *hq_amalloc(size_t);
extern void *hq_arealloc(void *, size_t);
extern void hq_afree(void *);
extern char *hq_astrdup(const char *);

static Layer lb, ld;
static char errbuf[300];
static int nopen;
static char dir_pdx[PATHMAX], dir_data[PATHMAX];

static void set_err(const char *what, const char *path)
{
	size_t i = 0;
	for (const char *p = path ? path : ""; *p && i < 200; p++)
		errbuf[i++] = *p;
	errbuf[i++] = ':';
	errbuf[i++] = ' ';
	for (const char *p = what; *p && i < sizeof errbuf - 1; p++)
		errbuf[i++] = *p;
	errbuf[i] = 0;
}

static Ent *find(Layer *l, const char *p)
{
	for (int i = 0; i < l->n; i++)
		if (l->e[i].live && !strcmp(l->e[i].path, p))
			return &l->e[i];
	return NULL;
}

static Ent *add(Layer *l, const char *p, int isdir, uint32_t size)
{
	Ent *e = find(l, p);
	if (!e) {
		if (l->n == l->cap) {
			l->cap = l->cap ? l->cap * 2 : 256;
			l->e = hq_arealloc(l->e, l->cap * sizeof *l->e);
		}
		e = &l->e[l->n++];
		e->path = hq_astrdup(p);
	}
	e->isdir = isdir;
	e->size = size;
	e->live = 1;
	return e;
}

static void drop(Ent *e)
{
	e->live = 0;
}

// Normalises into out; false for paths that climb out of the roots.
static int norm(const char *rel, char *out, size_t cap)
{
	while (*rel == '/')
		rel++;
	size_t n = strlen(rel);
	if (n >= cap) {
		set_err("path too long", rel);
		return 0;
	}
	memcpy(out, rel, n + 1);
	while (n > 0 && out[n - 1] == '/')
		out[--n] = 0;
	if (!strcmp(out, "."))
		out[0] = 0;
	for (const char *c = out; *c;) {
		const char *e = strchr(c, '/');
		size_t len = e ? (size_t)(e - c) : strlen(c);
		if (len == 2 && c[0] == '.' && c[1] == '.') {
			set_err("path escapes the sandbox", rel);
			return 0;
		}
		c += len + (e ? 1 : 0);
	}
	return 1;
}

static int parent_ok(Layer *l, const char *p)
{
	const char *s = strrchr(p, '/');
	if (!s)
		return 1;
	char par[PATHMAX];
	memcpy(par, p, s - p);
	par[s - p] = 0;
	Ent *e = find(l, par);
	return e && e->isdir;
}

static int is_root(const char *p) { return !*p; }

static Ent *lookup(const char *p, Layer **from)
{
	Ent *e = find(&ld, p);
	if (e) {
		*from = &ld;
		return e;
	}
	e = find(&lb, p);
	*from = &lb;
	return e;
}

static void host_path(char *out, const char *root, const char *rel)
{
	snprintf(out, PATHMAX * 2, "%s/%s", root, rel);
}

static const char *f_geterr(void) { return errbuf; }

static void collect(Layer *l, const char *dir, const char ***names, int *n, int *cap, int hidden)
{
	size_t dl = strlen(dir);
	for (int i = 0; i < l->n; i++) {
		Ent *e = &l->e[i];
		if (!e->live)
			continue;
		const char *p = e->path;
		if (dl) {
			if (strncmp(p, dir, dl) || p[dl] != '/')
				continue;
			p += dl + 1;
		}
		if (!*p || strchr(p, '/') || (!hidden && p[0] == '.'))
			continue;
		size_t pl = strlen(p);
		char *name = hq_amalloc(pl + 2);
		memcpy(name, p, pl);
		name[pl] = e->isdir ? '/' : 0;
		name[pl + 1] = 0;
		int dup = 0;
		for (int k = 0; k < *n; k++)
			dup |= !strcmp((*names)[k], name);
		if (dup) {
			hq_afree(name);
			continue;
		}
		if (*n == *cap) {
			*cap = *cap ? *cap * 2 : 32;
			*names = hq_arealloc((void *)*names, *cap * sizeof(char *));
		}
		(*names)[(*n)++] = name;
	}
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static int f_listfiles(const char *path, void (*cb)(const char *, void *), void *ud, int hidden)
{
	char p[PATHMAX];
	if (!norm(path, p, sizeof p))
		return -1;
	Ent *ed = find(&ld, p), *eb = find(&lb, p);
	if (!is_root(p) && !(ed && ed->isdir) && !(eb && eb->isdir)) {
		set_err("No such directory", path);
		return -1;
	}
	const char **names = NULL;
	int n = 0, cap = 0;
	collect(&ld, p, &names, &n, &cap, hidden);
	collect(&lb, p, &names, &n, &cap, hidden);
	qsort(names, n, sizeof(char *), cmp_str);
	for (int i = 0; i < n; i++) {
		cb(names[i], ud);
		hq_afree((void *)names[i]);
	}
	hq_afree((void *)names);
	return 0;
}

static int f_stat(const char *path, FileStat *out)
{
	char p[PATHMAX];
	if (!norm(path, p, sizeof p))
		return -1;
	Layer *l;
	Ent *e = lookup(p, &l);
	if (!e && !is_root(p)) {
		set_err("No such file or directory", path);
		return -1;
	}
	int isdir = !e || e->isdir;
	*out = (FileStat){ isdir, isdir ? 0 : e->size, 2000, 1, 1, 0, 0, 0 };
	return 0;
}

static int f_mkdir(const char *path)
{
	char p[PATHMAX];
	if (!norm(path, p, sizeof p))
		return -1;
	Ent *e = find(&ld, p);
	if (e && e->isdir)
		return 0;
	if (is_root(p) || e || !parent_ok(&ld, p)) {
		set_err("No such file or directory", path);
		return -1;
	}
	add(&ld, p, 1, 0);
	return 0;
}

static int f_unlink(const char *path, int recursive)
{
	char p[PATHMAX], hp_[PATHMAX * 2];
	if (!norm(path, p, sizeof p))
		return -1;
	Ent *e = find(&ld, p);
	if (is_root(p) || !e) {
		set_err("No such file or directory", path);
		return -1;
	}
	if (e->isdir) {
		size_t pl = strlen(p);
		for (int i = 0; i < ld.n; i++) {
			Ent *c = &ld.e[i];
			if (c->live && !strncmp(c->path, p, pl) && c->path[pl] == '/') {
				if (!recursive) {
					set_err("Directory not empty", path);
					return -1;
				}
				if (!c->isdir) {
					host_path(hp_, dir_data, c->path);
					hq_sh_remove(hp_);
				}
				drop(c);
			}
		}
	}
	host_path(hp_, dir_data, p);
	hq_sh_remove(hp_);
	drop(e);
	return 0;
}

static int f_rename(const char *from, const char *to)
{
	char a[PATHMAX], b[PATHMAX], ha[PATHMAX * 2], hb[PATHMAX * 2];
	if (!norm(from, a, sizeof a) || !norm(to, b, sizeof b))
		return -1;
	Ent *e = find(&ld, a);
	if (!e || !parent_ok(&ld, b)) {
		set_err("No such file or directory", from);
		return -1;
	}
	if (!e->isdir) {
		host_path(ha, dir_data, a);
		host_path(hb, dir_data, b);
		if (hq_sh_rename(ha, hb)) {
			set_err("rename failed", from);
			return -1;
		}
	}
	Ent *old = find(&ld, b);
	if (old)
		drop(old);
	Ent *ne = add(&ld, b, e->isdir, e->size);
	e = find(&ld, a);
	if (e == ne)
		return 0;
	drop(e);
	return 0;
}

static SDFile *f_open(const char *name, FileOptions mode)
{
	char p[PATHMAX], full[PATHMAX * 2];
	const char *fm;
	if (nopen >= MAX_OPEN) {
		set_err("too many open files", name);
		return NULL;
	}
	if (!norm(name, p, sizeof p))
		return NULL;
	struct SDF *s = hq_amalloc(sizeof *s);
	memset(s, 0, sizeof *s);
	if (mode & (kFileWrite | kFileAppend)) {
		Ent *e = find(&ld, p);
		if (is_root(p) || (e && e->isdir) || !parent_ok(&ld, p)) {
			set_err("cannot open for writing", name);
			hq_afree(s);
			return NULL;
		}
		host_path(full, dir_data, p);
		fm = (mode & kFileAppend) ? "ab" : "wb";
		s->canwrite = 1;
		s->size = (mode & kFileAppend) && e ? e->size : 0;
	} else if (mode & (kFileRead | kFileReadData)) {
		Ent *e = (mode & kFileReadData) ? find(&ld, p) : NULL;
		const char *root = dir_data;
		if (!e && (mode & kFileRead)) {
			e = find(&lb, p);
			root = dir_pdx;
		}
		if (!e) {
			set_err("No such file or directory", name);
			hq_afree(s);
			return NULL;
		}
		if (e->isdir) {
			set_err("Is a directory", name);
			hq_afree(s);
			return NULL;
		}
		host_path(full, root, p);
		fm = "rb";
		s->canread = 1;
		s->size = e->size;
	} else {
		set_err("invalid open mode", name);
		hq_afree(s);
		return NULL;
	}
	s->h = hq_sh_open(full, fm[0] == 'r' ? 1 : fm[0] == 'a' ? 9 : 5);
	if (s->h < 0) {
		set_err("host open failed", name);
		hq_afree(s);
		return NULL;
	}
	if (s->canwrite && fm[0] == 'a')
		s->pos = s->size;
	memcpy(s->path, p, strlen(p) + 1);
	nopen++;
	return s;
}

static int f_close(SDFile *h)
{
	struct SDF *s = h;
	if (!s)
		return -1;
	hq_sh_close(s->h);
	if (s->canwrite)
		add(&ld, s->path, 0, s->size);
	hq_afree(s);
	nopen--;
	return 0;
}

static int f_read(SDFile *h, void *buf, unsigned len)
{
	struct SDF *s = h;
	if (!s || !s->canread) {
		set_err("file not opened for reading", "");
		return -1;
	}
	int rem = hq_sh_read(s->h, buf, len);
	int got = rem < 0 ? -1 : (int)len - rem;
	if (got < 0) {
		set_err("read failed", "read");
		return -1;
	}
	s->pos += got;
	return got;
}

static int f_write(SDFile *h, const void *buf, unsigned len)
{
	struct SDF *s = h;
	if (!s || !s->canwrite) {
		set_err("file not opened for writing", "");
		return -1;
	}
	int rem = hq_sh_write(s->h, buf, len);
	if (rem != 0) {
		set_err("write failed", "write");
		return -1;
	}
	s->pos += len;
	if ((uint32_t)s->pos > s->size)
		s->size = s->pos;
	s->pending += len;
	return (int)len;
}

static int f_flush(SDFile *h)
{
	struct SDF *s = h;
	if (!s)
		return -1;
	int n = s->pending;
	s->pending = 0;
	return n;
}

static int f_tell(SDFile *h) { return h ? ((struct SDF *)h)->pos : -1; }

static int f_seek(SDFile *h, int pos, int whence)
{
	struct SDF *s = h;
	if (!s)
		return -1;
	int target = whence == SEEK_SET ? pos : whence == SEEK_CUR ? s->pos + pos : hq_sh_flen(s->h) + pos;
	if (target < 0 || hq_sh_seek(s->h, target)) {
		set_err("seek failed", "");
		return -1;
	}
	s->pos = target;
	return 0;
}

// Listing lines: "<B|D> <F|D> <size> <path>", the host's view of both roots before the run.
static void load_listing(const char *path)
{
	int h = hq_sh_open(path, 1);
	if (h < 0) {
		hq_eprintf("harness: cannot open listing %s\n", path);
		hq_exit(2);
	}
	int len = hq_sh_flen(h);
	char *buf = hq_amalloc(len + 1);
	hq_sh_read(h, buf, len);
	hq_sh_close(h);
	buf[len] = 0;
	for (char *line = buf; *line;) {
		char *end = strchr(line, '\n');
		if (end)
			*end = 0;
		char layer = line[0], kind = line[2];
		char *sp = strchr(line + 4, ' ');
		if (sp) {
			*sp = 0;
			add(layer == 'B' ? &lb : &ld, sp + 1, kind == 'D', (uint32_t)atoi(line + 4));
		}
		if (!end)
			break;
		line = end + 1;
	}
	hq_afree(buf);
}

void hq_files_init(const char *pdx, const char *data, const char *listing)
{
	snprintf(dir_pdx, sizeof dir_pdx, "%s", pdx);
	snprintf(dir_data, sizeof dir_data, "%s", data);
	load_listing(listing);
}

void hp_file_setup(struct playdate_file *f)
{
	*f = (struct playdate_file){ .geterr = f_geterr, .listfiles = f_listfiles, .stat = f_stat, .mkdir = f_mkdir,
		.unlink = f_unlink, .rename = f_rename, .open = f_open, .close = f_close, .read = f_read,
		.write = f_write, .flush = f_flush, .tell = f_tell, .seek = f_seek };
}

const char *hp_file_resolve_bundle(const char *rel, char *out, size_t cap)
{
	char p[PATHMAX];
	if (!norm(rel, p, sizeof p) || !find(&lb, p))
		return NULL;
	snprintf(out, cap, "%s/%s", dir_pdx, p);
	return out;
}

int hq_stat(const char *path, struct stat *st)
{
	size_t n = strlen(dir_pdx);
	memset(st, 0, sizeof *st);
	if (strncmp(path, dir_pdx, n) || path[n] != '/')
		return -1;
	Ent *e = find(&lb, path + n + 1);
	if (!e)
		return -1;
	st->st_mode = e->isdir ? S_IFDIR : S_IFREG;
	st->st_size = e->size;
	return 0;
}

typedef struct HQFile HQFile;
struct HQFile {
	int h;
	long pos, len;
};

HQFile *hq_fopen(const char *path, const char *mode)
{
	(void)mode;
	int h = hq_sh_open(path, 1);
	if (h < 0)
		return NULL;
	HQFile *f = hq_amalloc(sizeof *f);
	f->h = h;
	f->pos = 0;
	f->len = hq_sh_flen(h);
	return f;
}

int hq_fseek(HQFile *f, long off, int whence)
{
	long t = whence == SEEK_SET ? off : whence == SEEK_CUR ? f->pos + off : f->len + off;
	if (t < 0 || hq_sh_seek(f->h, (int)t))
		return -1;
	f->pos = t;
	return 0;
}

long hq_ftell(HQFile *f) { return f->pos; }

size_t hq_fread(void *buf, size_t sz, size_t n, HQFile *f)
{
	size_t want = sz * n;
	int rem = hq_sh_read(f->h, buf, want);
	size_t got = rem < 0 ? 0 : want - rem;
	f->pos += got;
	return sz ? got / sz : 0;
}

char *hq_fgets(char *buf, int n, HQFile *f)
{
	int i = 0;
	while (i < n - 1) {
		char c;
		if (hq_fread(&c, 1, 1, f) != 1)
			break;
		buf[i++] = c;
		if (c == '\n')
			break;
	}
	buf[i] = 0;
	return i ? buf : NULL;
}

int hq_fclose(HQFile *f)
{
	hq_sh_close(f->h);
	hq_afree(f);
	return 0;
}

unsigned hq_save_file(const unsigned char *buf, size_t n, const char *path)
{
	int h = hq_sh_open(path, 5);
	if (h < 0)
		return 79;
	int rem = hq_sh_write(h, buf, n);
	hq_sh_close(h);
	return rem ? 79 : 0;
}
