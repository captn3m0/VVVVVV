#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "hostpd.h"

enum { C_WAIT, C_DOWN, C_UP, C_SHOT, C_MENU, C_CRANK, C_CRANKBY, C_DOCK, C_LOG, C_QUIT, C_HEAP, C_EVENT, C_MENUIMAGE, C_SAMESHOT };

typedef struct {
	int op, n, line;
	float f;
	char *s;
	PDButtons b;
} Cmd;

static Cmd *cmds;
static int ncmds, cmd_i, wait_left;
bool hp_script_done;
const char *hp_shots_dir = "shots";
int hp_shot_scale = 1;


static PDButtons button_by_name(const char *s)
{
	static const struct { const char *n; PDButtons b; } t[] = { { "left", kButtonLeft }, { "right", kButtonRight },
		{ "up", kButtonUp }, { "down", kButtonDown }, { "a", kButtonA }, { "b", kButtonB } };
	for (size_t i = 0; i < sizeof t / sizeof *t; i++)
		if (!strcasecmp(s, t[i].n))
			return t[i].b;
	return 0;
}

static void add_cmd(Cmd c)
{
	cmds = realloc(cmds, (ncmds + 1) * sizeof *cmds);
	cmds[ncmds++] = c;
}

// Splits one token off *p; handles "quoted titles".
static char *next_tok(char **p)
{
	char *s = *p;
	while (*s == ' ' || *s == '\t')
		s++;
	if (!*s || *s == '#') {
		*p = s + strlen(s);
		return NULL;
	}
	char *start = s, *end;
	if (*s == '"') {
		start = ++s;
		while (*s && *s != '"')
			s++;
		end = s;
	} else {
		while (*s && *s != ' ' && *s != '\t')
			s++;
		end = s;
	}
	*p = *end ? end + 1 : end;
	*end = 0;
	return start;
}

static void script_fail(int line, const char *msg)
{
	fprintf(stderr, "hostpd: script line %d: %s\n", line, msg);
	exit(2);
}

void hp_script_load(const char *path)
{
	FILE *f = fopen(path, "r");
	if (!f)
{
		fprintf(stderr, "hostpd: cannot open script %s\n", path);
		exit(2);
	}
	char buf[1024];
	for (int line = 1; fgets(buf, sizeof buf, f); line++) {
		buf[strcspn(buf, "\r\n")] = 0;
		char *p = buf, *cmd = next_tok(&p);
		if (!cmd)
			continue;
		Cmd c = { .line = line };
		char *a = NULL, *b = NULL;
		if (!strcmp(cmd, "log")) {
			while (*p == ' ' || *p == '\t')
				p++;
			c.op = C_LOG;
			c.s = strdup(p);
			add_cmd(c);
			continue;
		}
		if (!strcmp(cmd, "heap")) {
			while (*p == ' ' || *p == '\t')
				p++;
			c.op = C_HEAP;
			c.s = strdup(p);
			add_cmd(c);
			continue;
		}
		a = next_tok(&p);
		b = next_tok(&p);
		if (!strcmp(cmd, "wait")) {
			if (!a) script_fail(line, "wait needs a frame count");
			c.op = C_WAIT;
			c.n = atoi(a);
			add_cmd(c);
		} else if (!strcmp(cmd, "press") || !strcmp(cmd, "down") || !strcmp(cmd, "up")) {
			if (!a || !(c.b = button_by_name(a))) script_fail(line, "expected a button: left right up down a b");
			c.op = strcmp(cmd, "up") ? C_DOWN : C_UP;
			add_cmd(c);
			if (!strcmp(cmd, "press")) {
				add_cmd((Cmd){ .op = C_WAIT, .n = b ? atoi(b) : 2, .line = line });
				add_cmd((Cmd){ .op = C_UP, .b = c.b, .line = line });
				add_cmd((Cmd){ .op = C_WAIT, .n = 1, .line = line });
			}
		} else if (!strcmp(cmd, "shot")) {
			if (!a || strstr(a, "..") || a[0] == '/') script_fail(line, "shot needs a plain NAME");
			c.op = C_SHOT;
			c.s = strdup(a);
			add_cmd(c);
		} else if (!strcmp(cmd, "sameshot")) {
			if (!a || strstr(a, "..") || a[0] == '/') script_fail(line, "sameshot needs a plain NAME");
			c.op = C_SAMESHOT;
			c.s = strdup(a);
			add_cmd(c);
		} else if (!strcmp(cmd, "menu")) {
			if (!a) script_fail(line, "menu needs a title");
			c.op = C_MENU;
			c.s = strdup(a);
			c.n = b ? atoi(b) : -1;
			add_cmd(c);
		} else if (!strcmp(cmd, "menuimage")) {
			if (!a || strstr(a, "..") || a[0] == '/') script_fail(line, "menuimage needs a plain NAME");
			c.op = C_MENUIMAGE;
			c.s = strdup(a);
			add_cmd(c);
		} else if (!strcmp(cmd, "crank") || !strcmp(cmd, "crankby")) {
			if (!a) script_fail(line, "crank needs degrees");
			c.op = strcmp(cmd, "crank") ? C_CRANKBY : C_CRANK;
			c.f = (float)atof(a);
			add_cmd(c);
		} else if (!strcmp(cmd, "dock")) {
			c.op = C_DOCK;
			add_cmd(c);
		} else if (!strcmp(cmd, "lock") || !strcmp(cmd, "unlock") || !strcmp(cmd, "lowpower")) {
			c.op = C_EVENT;
			c.n = !strcmp(cmd, "lock") ? kEventLock : !strcmp(cmd, "unlock") ? kEventUnlock : kEventLowPower;
			add_cmd(c);
		} else if (!strcmp(cmd, "quit")) {
			c.op = C_QUIT;
			add_cmd(c);
		} else {
			script_fail(line, "unknown command");
		}
	}
	fclose(f);
}

void hp_write_shot(const char *name)
{
	char path[PATH_MAX];
	size_t n = strlen(name);
	snprintf(path, sizeof path, "%s/%s%s", hp_shots_dir, name, (n > 4 && !strcmp(name + n - 4, ".png")) ? "" : ".png");
	if (hp_gfx_write_png(path, hp_shot_scale) == 0)
		printf("[hostpd] wrote %s (frame %d)\n", path, hp.frame);
	else
		hp.script_errors++;
}

static void exec_cmd(const Cmd *c)
{
	switch (c->op) {
	case C_WAIT: wait_left = c->n; break;
	case C_DOWN: hp_input_down(c->b, true); break;
	case C_UP: hp_input_down(c->b, false); break;
	case C_SHOT: hp_write_shot(c->s); break;
	case C_MENU:
		if (hp_menu_fire(c->s, c->n)) {
			fprintf(stderr, "hostpd: script line %d: no menu item \"%s\"\n", c->line, c->s);
			hp.script_errors++;
		}
		break;
	case C_SAMESHOT: {
		char path[PATH_MAX];
		snprintf(path, sizeof path, "%s/shots/%s.pbm", hp.data, c->s);
		int diff = hp_gfx_diff_pbm(path);
		if (diff) {
			fprintf(stderr, "hostpd: script line %d: game capture %s %s the displayed frame (frame %d)\n", c->line, c->s,
				diff < 0 ? "is unreadable, cannot compare with" : "differs from", hp.frame);
			if (diff > 0)
				fprintf(stderr, "hostpd: %d pixels differ\n", diff);
			hp.script_errors++;
		}
		break;
	}
	case C_MENUIMAGE: {
		char path[PATH_MAX];
		size_t n = strlen(c->s);
		snprintf(path, sizeof path, "%s/%s%s", hp_shots_dir, c->s, (n > 4 && !strcmp(c->s + n - 4, ".png")) ? "" : ".png");
		if (hp_menu_image_save(path))
			hp.script_errors++;
		break;
	}
	case C_CRANK: hp_crank_set(c->f); break;
	case C_CRANKBY: hp_crank_by(c->f); break;
	case C_DOCK: hp_crank_dock(); break;
	case C_LOG: printf("[script] %s\n", c->s); break;
	case C_QUIT: hp.quit = true; break;
	case C_HEAP: hp_heap_print(c->s); break;
	case C_EVENT: hp.handler(&hp.api, (PDSystemEvent)c->n, 0); break;
	}
}

// Runs script commands up to the next frame boundary; false once the script is over.
bool hp_script_boundary(void)
{
	while (wait_left == 0) {
		if (cmd_i >= ncmds || hp.quit) {
			hp_script_done = true;
			return false;
		}
		exec_cmd(&cmds[cmd_i++]);
	}
	wait_left--;
	return true;
}
