#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pd_tone.h"

typedef struct
{
    char type;
    int tol;
    char name[128];
    int w, h;
    uint8_t* px;
    long long value;
} Rec;

static int next(FILE* f, Rec* r)
{
    int t = fgetc(f);
    if (t == EOF)
    {
        return 0;
    }
    r->type = (char) t;
    r->tol = fgetc(f);
    uint16_t n;
    if (fread(&n, 2, 1, f) != 1)
    {
        return 0;
    }
    memset(r->name, 0, sizeof(r->name));
    if (fread(r->name, 1, n, f) != n)
    {
        return 0;
    }
    if (r->type == 'F')
    {
        return fread(&r->value, 8, 1, f) == 1;
    }
    int32_t wh[2];
    if (fread(wh, 4, 2, f) != 2)
    {
        return 0;
    }
    r->w = wh[0];
    r->h = wh[1];
    r->px = (uint8_t*) malloc((size_t) r->w * (size_t) r->h * 4);
    return fread(r->px, 4, (size_t) r->w * (size_t) r->h, f) == (size_t) r->w * (size_t) r->h;
}

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        return 2;
    }
    FILE* fa = fopen(argv[1], "rb");
    FILE* fb = fopen(argv[2], "rb");
    int verbose = argc > 3;
    if (!fa || !fb)
    {
        fprintf(stderr, "cannot open dumps\n");
        return 2;
    }
    int cases = 0, exact = 0, tolerated = 0, failed = 0, maxdiff = 0, info = 0, infoworst = 0;
    long long hist[256] = {0};
    Rec a, b;
    while (next(fa, &a) && next(fb, &b))
    {
        cases++;
        if (strcmp(a.name, b.name) != 0 || a.type != b.type)
        {
            printf("MISMATCHED RECORDS %s / %s\n", a.name, b.name);
            return 1;
        }
        if (a.type == 'F')
        {
            if (a.value == b.value)
            {
                exact++;
            }
            else
            {
                failed++;
                printf("FAIL fact %s: sdl=%lld pd=%lld\n", a.name, a.value, b.value);
            }
            continue;
        }
        int worst = 0, bad = 0, firstx = -1, firsty = -1, worst_alpha = 0;
        int sg = 0, pg = 0, sa = 0, pa = 0;
        for (int i = 0; i < a.w * a.h; i++)
        {
            const uint8_t* s = a.px + i * 4;
            const uint8_t* p = b.px + i * 4;
            int eg = PD_GrayFormula(s[0], s[1], s[2]);
            int dg = abs(eg - p[0]);
            int da = abs(s[3] - p[3]);
            int d = dg > da ? dg : da;
            worst_alpha = da > worst_alpha ? da : worst_alpha;
            if (d > worst)
            {
                worst = d;
            }
            if (d > a.tol && bad++ == 0)
            {
                firstx = i % a.w;
                firsty = i / a.w;
                sg = eg;
                pg = p[0];
                sa = s[3];
                pa = p[3];
            }
        }
        hist[worst > 255 ? 255 : worst]++;
        if (a.tol >= 100)
        {
            info++;
            infoworst = worst > infoworst ? worst : infoworst;
            if (worst_alpha)
            {
                failed++;
                printf("FAIL %s: alpha differs by up to %d (informational gray tolerance does not cover alpha)\n", a.name, worst_alpha);
            }
            free(a.px);
            free(b.px);
            continue;
        }
        if (worst > maxdiff)
        {
            maxdiff = worst;
        }
        if (bad)
        {
            failed++;
            printf("FAIL %s: %d px beyond tol %d (worst %d), first at %d,%d sdl gray %d a %d, pd gray %d a %d\n", a.name, bad, a.tol, worst, firstx, firsty, sg, sa, pg, pa);
        }
        else if (worst == 0)
        {
            exact++;
        }
        else
        {
            tolerated++;
            if (verbose)
            {
                printf("tolerated %s: worst %d (tol %d)\n", a.name, worst, a.tol);
            }
        }
        free(a.px);
        free(b.px);
    }
    printf("cases %d: exact %d, tolerated %d, failed %d, max diff (excluding informational) %d\n", cases, exact, tolerated, failed, maxdiff);
    printf("informational hue-blend cases (tolerance not applicable): %d, worst gray diff %d\n", info, infoworst);
    return failed ? 1 : 0;
}
