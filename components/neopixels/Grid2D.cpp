#include <Grid2D.hpp>
#include <collections.hpp>

namespace Neopixel
{
Grid2D::Grid2D(const Strips* strips, bool flip, float aspect)
{
    cols = strips->count;
    rows = strips->getLongestLine();
    for (int c=0; c<cols; ++c) count += strips->element[c].count;
    points = new Point[count];
    hw = (cols - 1) * 0.5f * aspect;
    hh = (rows - 1) * 0.5f;

    Point* p = points;
    for (int c=0; c<cols; ++c)
    {
        const auto & s = strips->element[c];
        const float k = s.count > 1 ? float(rows - 1) / float(s.count - 1) : 0.0f;
        // dir > 0 : row 0 is the first led of the strip, dir < 0 : the last one
        const bool reversed = (s.dir < 0) != flip;
        for (int j=0; j<s.count; ++j, ++p)
        {
            p->idx = reversed ? s.first + s.count - 1 - j : s.first + j;
            p->col = c;
            p->row = j * k;
            p->x = (c - (cols - 1) * 0.5f) * aspect;
            p->y = p->row - hh;
        }
    }
}
Grid2D::~Grid2D()
{
    delete[] points;
}
}
