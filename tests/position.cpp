#define NOMINMAX
#include "tray_position.h"
#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { std::printf("Failed at line %d: %s\n",__LINE__,#condition); return 1; } } while (0)

int main() {
    const RECT work{0,0,1920,1040};
    const RECT overflow{1420,910,1460,950};
    const RECT taskbar{1500,1040,1540,1080};
    auto icon=qb::clickedIcon(overflow,{1431,919},12);
    CHECK(EqualRect(&icon,&overflow));
    for (int h:{310,425,710}) {
        auto panel=qb::placeTrayPanel(work,icon,310,h,96);
        CHECK(panel.box.left==1440-155 && panel.box.bottom==work.bottom && panel.dy==1);
        auto pinned=qb::placeTrayPanel(work,taskbar,310,h,96);
        CHECK(pinned.box.left==1520-155 && pinned.box.bottom==work.bottom);
    }
    // An obsolete chevron rectangle must not override the click's horizontal position.
    auto fallback=qb::clickedIcon(taskbar,{1440,930},12);
    auto panel=qb::placeTrayPanel(work,fallback,310,360,96);
    CHECK(panel.box.left==1440-155 && panel.box.bottom==work.bottom);
    auto top=qb::placeTrayPanel(work,{700,-40,740,0},310,430,96);
    CHECK(top.box.top==0 && top.dy==-1);
    auto side=qb::placeTrayPanel(work,{-36,600,0,640},310,430,96);
    CHECK(side.box.left==0 && side.box.top==405 && side.dx==-1);
    auto right=qb::placeTrayPanel(work,{1880,90,1920,130},310,450,96,{0,0,1920,1080});
    CHECK(right.box.right==1910 && right.box.bottom==work.bottom && right.dy==1);
    auto topOverflow=qb::placeTrayPanel(work,{700,100,740,140},310,430,96,{0,-40,1920,1040});
    CHECK(topOverflow.box.top==work.top && topOverflow.dy==-1);
    auto sideOverflow=qb::placeTrayPanel(work,{62,600,98,640},310,430,96,{-36,0,1920,1040});
    CHECK(sideOverflow.box.left==work.left && sideOverflow.box.top==405 && sideOverflow.dx==-1);
    // 150% secondary monitor to the left. A tall overview scrolls in place.
    auto other=qb::placeTrayPanel({-1920,0,0,1020},{-900,830,-840,890},465,1065,144);
    CHECK(other.box.left==-1102 && other.box.bottom==1020 && other.box.top==15);
    for (int dpi:{96,120,144,192}) for (int y:{670,810,970,1060}) {
        auto p=qb::placeTrayPanel(work,{1250,y-12,1274,y+12},MulDiv(310,dpi,96),
                                  MulDiv(604,dpi,96),dpi,{0,0,1920,1080});
        CHECK(p.box.bottom==work.bottom && qb::iconCenter(p.box).x==1262);
    }
    const RECT screen{0,0,1920,1080};
    const RECT flyout{1510,888,1720,1028};
    for (int x:{1534,1615,1696}) for (int y:{910,950,990}) {
        for (int width:{230,310}) for (int h:{310,604,710}) {
            auto p=qb::placeTrayPanel(work,{x-12,y-12,x+12,y+12},width,h,96,screen,flyout);
            CHECK(qb::iconCenter(p.box).x==x && p.box.bottom==flyout.top);
            CHECK(p.dx==0 && p.dy==1);
            CHECK(p.box.right-p.box.left==width && p.box.bottom-p.box.top==h);
        }
    }
    auto leftCorner=qb::placeTrayPanel(work,{48,950,72,974},310,600,96,screen,{30,900,242,1030});
    CHECK(leftCorner.box.left==10 && leftCorner.box.bottom==900);
    auto scaled=qb::placeTrayPanel({-1920,0,0,1020},{-300,900,-264,936},465,910,144,
                                   {-1920,0,0,1080},{-390,820,-75,1008});
    CHECK(qb::iconCenter(scaled.box).x==-282 && scaled.box.bottom==820 && scaled.box.top==15);
    auto vertical=qb::placeTrayPanel(work,{36,880,72,920},310,430,96,{-36,0,1920,1040},{8,780,220,990});
    CHECK(vertical.box.left==10 && vertical.box.bottom==780 && vertical.dy==1);
    auto narrow=qb::placeTrayPanel({0,0,640,960},{285,860,315,890},310,500,96,
                                   {0,0,640,1000},{235,808,445,948});
    CHECK(narrow.box.bottom==808 && qb::iconCenter(narrow.box).x==300);
    auto clipped=qb::placeTrayPanel({0,0,608,608},{344,471,384,511},310,604,96,
                                    {0,0,608,656},{340,467,550,596});
    CHECK(qb::iconCenter(clipped.box).x==364 && clipped.box.bottom==467 && clipped.box.top==10);
    auto onTop=qb::placeTrayPanel(work,{700,100,740,140},310,430,96,{0,-40,1920,1040},{680,12,890,150});
    CHECK(onTop.box.top==150 && onTop.dy==-1 && qb::iconCenter(onTop.box).x==720);
    auto stale=qb::placeTrayPanel(work,taskbar,310,604,96,screen,flyout);
    CHECK(stale.box.bottom==work.bottom && qb::iconCenter(stale.box).x==1520);
    for (int dpi:{96,120,144,192}) {
        auto px=[dpi](int dip){return MulDiv(dip,dpi,96);};
        const int x=work.right-px(362);
        const int y=work.bottom-px(117);
        const RECT bounds{x-px(24),y-px(24),x+px(186),y+px(105)};
        auto p=qb::placeTrayPanel(work,qb::clickedIcon(taskbar,{x,y},px(12)),px(310),px(604),dpi,screen,bounds);
        CHECK(qb::iconCenter(p.box).x==x && p.box.bottom==bounds.top && p.box.top>=px(10));

        const RECT row{px(100),bounds.top-px(76),px(398),bounds.top-px(52)};
        for (int click:{px(130),px(249),px(385)}) {
            auto menu=qb::placeRowMenu(work,row,click,px(248),px(352),dpi,bounds);
            CHECK(menu.left==std::max(px(10),click-px(248)/2));
            CHECK(menu.bottom==row.top-px(2) && menu.top>=px(10));
            CHECK(menu.right-menu.left==px(248));
        }
    }
    auto byEdge=qb::placeRowMenu(work,{1600,900,1900,924},1880,248,352,96);
    CHECK(byEdge.right==1910 && byEdge.bottom==898);
    auto byTop=qb::placeRowMenu(work,{50,28,348,52},100,248,352,96);
    CHECK(byTop.top==54 && byTop.left==10);
    auto aboveOverflow=qb::placeRowMenu(work,{300,256,598,280},444,248,352,96,{380,332,590,462});
    CHECK(aboveOverflow.bottom==254 && aboveOverflow.top==10 && qb::iconCenter(aboveOverflow).x==444);
    auto secondary=qb::placeRowMenu({-1920,-200,0,820},{-760,680,-313,716},-670,372,528,144);
    CHECK(qb::iconCenter(secondary).x==-670 && secondary.bottom==677);
    // Header, add row and the service tile share the same click alignment.
    for (const RECT row:{RECT{1408,410,1706,447},RECT{1408,736,1706,760},RECT{1558,351,1632,387}}) {
        for (int x:{int(row.left+9),int(qb::iconCenter(row).x),int(row.right-9)}) {
            auto popup=qb::placeRowMenu(work,row,x,231,153,96,flyout);
            CHECK(qb::iconCenter(popup).x==x && popup.bottom==row.top-2);
        }
    }
    // A long account list below a top-edge heading still clears Explorer.
    auto longList=qb::placeRowMenu(work,{1458,60,1756,97},1691,310,1200,96,flyout);
    CHECK(longList.top==99 && longList.bottom==flyout.top-10 && qb::iconCenter(longList).x==1691);
    // Tall platform menu at the bottom of Settings. The last item aligns
    // to the highlighted row. Short menus start on that same row.
    for (int dpi:{96,120,144,168,192}) for (int side:{1,-1}) {
        auto px=[dpi](int dip){return MulDiv(dip,dpi,96);};
        RECT area{-px(1280),-px(120),0,px(800)};
        int x=side>0?-px(990):-px(310);
        RECT parent{x,px(335),x+px(257),px(713)};
        RECT row{x,px(645),parent.right,px(677)};
        auto child=qb::placeSubmenu(area,parent,row,px(211),px(561),px(4),dpi);
        CHECK(side>0?child.left==parent.right:child.right==parent.left);
        CHECK(child.bottom==row.bottom+px(4) && child.top==child.bottom-px(561));
        auto shortMenu=qb::placeSubmenu(area,parent,row,px(211),px(104),px(4),dpi);
        CHECK(shortMenu.top==row.top-px(4));
        POINT start=qb::iconCenter(row);
        for (int step=1;step<=9;step++) {
            int dx=(side>0?child.left-start.x:start.x-child.right)*step/10;
            for (LONG y:{child.top,qb::iconCenter(child).y,child.bottom}) {
                POINT cursor{start.x+side*dx,start.y+(y-start.y)*step/10};
                CHECK(qb::submenuProgress(start,cursor,child,dpi)==dx);
            }
        }
        CHECK(!qb::submenuProgress(start,{start.x,start.y-px(32)},child,dpi));
        CHECK(!qb::submenuProgress(start,{start.x-side*px(12),start.y-px(12)},child,dpi));
        CHECK(!qb::submenuProgress(start,{start.x+side*px(15),start.y+px(32)},child,dpi));
        CHECK(!qb::submenuProgress(start,{start.x+side*px(15),start.y-px(128)},child,dpi));
    }
    auto fromOverflow=qb::placeSubmenu(work,{1270,500,1520,860},{1270,600,1520,632},211,1100,4,96,flyout);
    CHECK(fromOverflow.left==1520 && fromOverflow.top==6 && fromOverflow.bottom==flyout.top-6);
    auto central=qb::placeSubmenu({0,0,900,700},{100,120,360,525},{100,310,360,342},210,561,4,96);
    CHECK(central.left==360 && central.top>=0 && central.bottom<=700 && central.top<310 && central.bottom>342);
    return 0;
}
