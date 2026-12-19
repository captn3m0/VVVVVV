#ifndef STUB_GRAPHICS_H
#define STUB_GRAPHICS_H

struct GraphicsStub
{
    int reloads;
    bool ok;
    bool reloadresources(void)
    {
        reloads++;
        return ok;
    }
};

extern GraphicsStub graphics;

#endif
