#include <string.h>
#include <stdio.h>
#include "pd_api.h"

static PlaydateAPI *pd;
static int x = 20, y = 100, frames, cb_hits, check_val = 1;
static PDMenuItem *mi_action, *mi_check, *mi_opt;
static FilePlayer *music;
static SamplePlayer *sp;

static void list_cb(const char *name, void *ud) { pd->system->logToConsole("  ls: %s", name); }
static void menu_cb(void *ud) { cb_hits++; pd->system->logToConsole("menu cb %s hits=%d chk=%d opt=%d", (const char *)ud, cb_hits, pd->system->getMenuItemValue(mi_check), pd->system->getMenuItemValue(mi_opt)); }
static void fin_cb(SoundSource *s, void *ud) { pd->system->logToConsole("music finished at frame %d", frames); }

static void file_tests(void)
{
	const struct playdate_file *f = pd->file;
	char buf[64] = { 0 };
	SDFile *h = f->open("save.dat", kFileWrite);
	pd->system->logToConsole("open write: %p", (void *)h);
	f->write(h, "hello save", 10);
	f->close(h);
	h = f->open("save.dat", kFileAppend);
	f->write(h, "+more", 5);
	f->close(h);
	h = f->open("save.dat", kFileReadData);
	int n = f->read(h, buf, 63);
	pd->system->logToConsole("read back %d: %s tell=%d", n, buf, f->tell(h));
	f->seek(h, 6, SEEK_SET);
	n = f->read(h, buf, 4);
	buf[n] = 0;
	pd->system->logToConsole("seek read: %s", buf);
	f->close(h);
	h = f->open("hello.txt", kFileRead);
	n = h ? f->read(h, buf, 63) : -1;
	if (n >= 0) buf[n] = 0;
	pd->system->logToConsole("bundle read %d: %s", n, buf);
	if (h) f->close(h);
	h = f->open("hello.txt", kFileReadData);
	pd->system->logToConsole("hello.txt in data only: %p (%s)", (void *)h, f->geterr());
	h = f->open("hello.txt", kFileRead | kFileReadData);
	pd->system->logToConsole("hello.txt either: %p", (void *)h);
	if (h) f->close(h);
	h = f->open("../escape.txt", kFileWrite);
	pd->system->logToConsole("escape: %p (%s)", (void *)h, f->geterr());
	h = f->open("/abs.txt", kFileWrite);
	if (h) f->close(h);
	pd->system->logToConsole("mkdir: %d", f->mkdir("sub"));
	h = f->open("sub/x.bin", kFileWrite);
	f->close(h);
	pd->system->logToConsole("rename: %d", f->rename("sub/x.bin", "sub/y.bin"));
	FileStat st;
	pd->system->logToConsole("stat y.bin: %d size=%u isdir=%d", f->stat("sub/y.bin", &st), st.size, st.isdir);
	pd->system->logToConsole("stat sub: %d isdir=%d", f->stat("sub", &st), st.isdir);
	pd->system->logToConsole("listfiles /:");
	f->listfiles("", list_cb, NULL, 0);
	pd->system->logToConsole("listfiles sub:");
	f->listfiles("sub", list_cb, NULL, 0);
	pd->system->logToConsole("listfiles nope: %d", f->listfiles("nope", list_cb, NULL, 0));
	pd->system->logToConsole("unlink sub nonrec: %d, rec: %d", f->unlink("sub", 0), f->unlink("sub", 1));
	pd->system->logToConsole("unlink bundle file: %d", f->unlink("hello.txt", 0));
	pd->system->logToConsole("read from write handle: %d", (h = f->open("save.dat", kFileAppend)) ? f->read(h, buf, 4) : -9);
	if (h) f->close(h);
}

static void sound_tests(void)
{
	const struct playdate_sound *s = pd->sound;
	music = s->fileplayer->newPlayer();
	s->fileplayer->loadIntoPlayer(music, "music/3");
	s->fileplayer->setFinishCallback(music, fin_cb, NULL);
	s->fileplayer->play(music, 1);
	FilePlayer *bad = s->fileplayer->newPlayer();
	pd->system->logToConsole("missing load=%d play=%d", s->fileplayer->loadIntoPlayer(bad, "music/nope"), s->fileplayer->play(bad, 1));
	AudioSample *smp = s->sample->load("assets/beep");
	pd->system->logToConsole("sample %p len=%.3f; missing=%p err=%s", (void *)smp, smp ? s->sample->getLength(smp) : -1.f, (void *)s->sample->load("zzz"), s->getError());
	sp = s->sampleplayer->newPlayer();
	s->sampleplayer->setSample(sp, smp);
	s->sampleplayer->play(sp, 0, 1.0f);
	pd->system->logToConsole("music len=%.3f", s->fileplayer->getLength(music));
}

static int update(void *ud)
{
	PDButtons cur, pushed, released;
	pd->system->getButtonState(&cur, &pushed, &released);
	if (cur & kButtonLeft) x -= 2;
	if (cur & kButtonRight) x += 2;
	if (cur & kButtonUp) y -= 2;
	if (cur & kButtonDown) y += 2;
	if (pushed) pd->system->logToConsole("f%d pushed=%02x", frames, pushed);
	if (released) pd->system->logToConsole("f%d released=%02x", frames, released);
	float c = pd->system->getCrankChange();
	if (c != 0) pd->system->logToConsole("f%d crank change %.1f angle %.1f", frames, c, pd->system->getCrankAngle());
	pd->graphics->clear(kColorWhite);
	pd->graphics->fillRect(x, y, 30, 30, kColorBlack);
	pd->graphics->drawRect(x - 4, y - 4, 38, 38, kColorBlack);
	uint8_t *fb = pd->graphics->getFrame();
	for (int r = 10; r < 14; r++) memset(fb + r * LCD_ROWSIZE, 0x55, 50);
	pd->graphics->markUpdatedRows(10, 13);
	if (frames % 30 == 0) pd->system->logToConsole("f%d t=%u ms elapsed=%.2f", frames, pd->system->getCurrentTimeMilliseconds(), pd->system->getElapsedTime());
	if (frames == 3) pd->system->getAccelerometer(NULL, NULL, NULL);
	if (frames == 5) pd->graphics->drawLine(0, 0, 10, 10, 1, kColorBlack);
	frames++;
	return 1;
}

int eventHandler(PlaydateAPI *p, PDSystemEvent e, uint32_t arg)
{
	if (e == kEventInit) {
		pd = p;
		const char *opts[] = { "one", "two", "three" };
		mi_action = pd->system->addMenuItem("Reset", menu_cb, "reset");
		mi_check = pd->system->addCheckmarkMenuItem("Sound", 1, menu_cb, "check");
		mi_opt = pd->system->addOptionsMenuItem("Mode", opts, 3, menu_cb, "opts");
		pd->system->logToConsole("menu 4th: %p", (void *)pd->system->addMenuItem("Extra", menu_cb, NULL));
		pd->system->logToConsole("init, refresh=%.1f w=%d", pd->display->getRefreshRate(), pd->display->getWidth());
		file_tests();
		sound_tests();
		pd->system->setUpdateCallback(update, NULL);
	}
	if (e == kEventPause) pd->system->logToConsole("event pause");
	if (e == kEventResume) pd->system->logToConsole("event resume");
	if (e == kEventTerminate) pd->system->logToConsole("event terminate, frames=%d", frames);
	return 0;
}
