#ifndef SCREEN_GEOMETRY_H
#define SCREEN_GEOMETRY_H

// Half-open rectangle.
struct Rect
{
    int x0, y0, x1, y1;
};

// What a screen mode displays. The physical size is what the packet holds; the logical size
// has square pixels, so a wide-pixel mode (80 x 220 for a 320 x 220 picture) or a tall-pixel
// one (320 x 200 for 320 x 240) keeps its aspect.
struct ScreenGeometry
{
    int physW, physH, logW, logH, bpp;
    bool stretch; // fill the whole canvas, ignoring the aspect ratio
};

// Where the image lands on the physical canvas; letterboxed, or with crop, covering it (so the
// rectangle may extend past the canvas). Same arithmetic as the Go server's fitRect.
Rect fit_rect(int srcW, int srcH, const ScreenGeometry &geometry, bool crop);

#endif // SCREEN_GEOMETRY_H
