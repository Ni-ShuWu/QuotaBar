#pragma once
#include <algorithm>
#include <cstdint>

namespace qb::submenu {
// Half-open edges in each toolkit's native screen coordinates.
struct Rect { int left,top,right,bottom; };
struct Point { int x,y; };

inline Rect place(Rect work,Rect parent,Rect row,int width,int desired,int pad,int margin,Rect avoid={}) {
    const int leftRoom=parent.left-work.left,rightRoom=work.right-parent.right;
    const bool right=rightRoom>=width || (leftRoom<width && rightRoom>=leftRoom);
    const int x=std::clamp(right?parent.right:parent.left-width,work.left,std::max(work.left,work.right-width));
    if (avoid.top<avoid.bottom && avoid.left<avoid.right && x<avoid.right && x+width>avoid.left) {
        if (row.bottom<=avoid.top) work.bottom=std::min(work.bottom,avoid.top);
        if (row.top>=avoid.bottom) work.top=std::max(work.top,avoid.bottom);
    }
    const int top=work.top+margin,bottom=work.bottom-margin;
    const int height=std::min(desired,std::max(1,bottom-top));
    const int down=row.top-pad,up=row.bottom+pad-height;
    const int y=std::clamp(down+height<=bottom?down:up,top,std::max(top,bottom-height));
    return {x,y,x+width,y+height};
}

// Keep the opener while the pointer moves toward the near edge of the
// child, allowing a little vertical jitter along either side of the triangle.
inline constexpr int dwellMs=260;
inline int progress(Point start,Point point,Rect child,int tolerance) {
    if (child.left>=child.right || child.top>=child.bottom) return 0;
    const bool right=start.x<child.left;
    const int width=right?child.left-start.x:start.x-child.right;
    const int dx=right?point.x-start.x:start.x-point.x;
    if (dx<=0 || dx>width) return 0;
    const int64_t slope=1LL*(point.y-start.y)*width;
    const int64_t slop=1LL*tolerance*width;
    if (slope<1LL*(child.top-start.y)*dx-slop || slope>1LL*(child.bottom-start.y)*dx+slop)
        return 0;
    return dx;
}
}
