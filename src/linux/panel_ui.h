#pragma once
#include "menu_ui.h"
#include <QtCore/QElapsedTimer>
#include <QtGui/QPainter>
#include <QtGui/QWheelEvent>
#include <QtSvg/QSvgRenderer>
#include <QtWidgets/QApplication>
#include <QtWidgets/QHBoxLayout>
#include <functional>

namespace linux_ui {
inline QPixmap symbol(QString id,QColor ink,int size) {
    if (id=="zhipu") id="zai";
    if (id.startsWith("moonshot")) id="kimi";
    id=id.section('-',0,0);
    QPixmap result(size*2,size*2);
    result.setDevicePixelRatio(2);
    result.fill(Qt::transparent);
    QPainter p(&result);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(ink);
    p.setPen(Qt::NoPen);
    if (id=="overview") {
        for (int x:{1,9}) for (int y:{1,9}) p.drawRoundedRect(x,y,5,5,1.5,1.5);
    } else if (id=="more" || id=="report") {
        for (int x:{3,8,13}) p.drawEllipse(QPointF(x,8),1.6,1.6);
    } else if (id=="add" || id=="chart" || id=="status" || id=="lock" || id=="pin") {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink,1.3,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        if (id=="pin") {
            p.drawPolygon(QPolygonF{{7,2},{14,9},{12,9},{9,12},{9,14},{2,7},{4,7},{7,4}});
            p.drawLine(5,11,2,14);
        } else if (id=="add") {
            p.drawEllipse(QPointF(8,4),3,3);
            p.drawPolyline(QPolygonF{{7,7},{7,13},{8,14},{10,12},{9,10},{10,9},{9,7}});
        } else if (id=="chart") {
            for (int i=0;i<3;++i) p.drawRoundedRect(1+i*5,8-i*3,3,6+i*3,1,1);
        } else if (id=="lock") {
            p.drawRoundedRect(2,6,11,8,1,1);
            p.drawArc(4,1,7,10,0,180*16);
        } else p.drawPolyline(QPolygonF{{1,8},{4,8},{6,2},{8,14},{11,5},{12,8},{15,8}});
    } else {
        QSvgRenderer svg(":/icons/"+id+".svg");
        svg.render(&p,QRectF(0,0,size,size));
        p.setCompositionMode(QPainter::CompositionMode_SourceIn);
        p.fillRect(0,0,size,size,ink);
    }
    return result;
}

// Only repaint the small status icon while a request is in flight.
class RefreshButton final:public QPushButton {
    QTimer pulse,success;
    int angle=0;
    bool running=false;
    void paintEvent(QPaintEvent* event) override {
        QPushButton::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(palette().buttonText().color(),1.3,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.translate(8,height()/2);
        if (success.isActive()) {
            p.drawPolyline(QPolygonF{{-4,0},{-1,3},{4,-3}});
            return;
        }
        if (running) p.rotate(angle);
        p.drawArc(QRectF(-4,-4,8,8),-35*16,-293*16);
        p.drawPolyline(QPolygonF{{0,-2},{4,-2},{4,-6}});
    }
public:
    RefreshButton() {
        pulse.setInterval(45);
        success.setSingleShot(true);
        connect(&pulse,&QTimer::timeout,this,[this]{angle=(angle+18)%360;update();});
        connect(&success,&QTimer::timeout,this,[this]{update();});
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    }
    void status(const QString& caption,bool busy,bool completed,bool failed) {
        running=busy;
        if (busy && !pulse.isActive()) pulse.start();
        if (!busy) pulse.stop();
        if (busy || failed) success.stop();
        else if (completed) success.start(1400);
        setText(caption);
        update();
    }
};

class ProviderTab final:public MenuButton {
    QString id;
    QPixmap mark;
    bool active=false;
    bool drag=false,drop=false;
    QPoint origin;
    int wheelDistance=0;
    QElapsedTimer wheelTime;
    double percent=-1;
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button()==Qt::LeftButton) origin=e->globalPosition().toPoint();
        MenuButton::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        auto point=e->globalPosition().toPoint();
        if (moveTab && (e->buttons() & Qt::LeftButton) &&
            (drag || (point-origin).manhattanLength()>=QApplication::startDragDistance())) {
            drag=true;
            setDown(false);
            setCursor(Qt::ClosedHandCursor);
            moveTab(point,false);
            return;
        }
        MenuButton::mouseMoveEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (drag && e->button()==Qt::LeftButton) {
            drag=false;
            setCursor(Qt::PointingHandCursor);
            moveTab(e->globalPosition().toPoint(),true);
            return;
        }
        MenuButton::mouseReleaseEvent(e);
    }
    void wheelEvent(QWheelEvent* e) override {
        if (!step || drag) return;
        if (!wheelTime.isValid() || wheelTime.elapsed()>500) wheelDistance=0;
        wheelTime.start();
        wheelDistance+=e->angleDelta().y()?e->angleDelta().y():e->angleDelta().x();
        if (std::abs(wheelDistance)>=120) {
            step(wheelDistance>0?-1:1);
            wheelDistance%=120;
        }
        e->accept();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        if (active || underMouse() || hasFocus()) {
            p.setBrush(active?QColor("#3478f6"):QColor(95,140,222,65));
            p.drawRoundedRect(rect().adjusted(2,0,-2,0),6,6);
        }
        if (drop) {
            p.setBrush(QColor(95,140,222,55));
            p.setPen(QPen(active?QColor("white"):QColor("#498cff"),2));
            p.drawRoundedRect(rect().adjusted(3,1,-3,-1),5,5);
        }
        if (drag) p.setOpacity(0.55);
        p.drawPixmap(width()/2-8,2,mark);
        auto f=font();
        f.setPixelSize(10);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(active?Qt::white:palette().windowText().color());
        p.drawText(2,17,width()-4,15,Qt::AlignCenter,p.fontMetrics().elidedText(text(),Qt::ElideRight,width()-4));
        if (!active && percent>=0) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(137,139,163,130));
            p.drawRoundedRect(width()/2-18,32,36,3,1.5,1.5);
            p.setBrush(QColor(id=="antigravity"?"#5fbe80":"#49a3b0"));
            p.drawRoundedRect(QRectF(width()/2-18,32,36*percent/100,3),1.5,1.5);
        }
    }
public:
    std::function<void(QPoint,bool)> moveTab;
    std::function<void(int)> step;
    void markDrop(bool on) { drop=on; update(); }
    ProviderTab() {
        setFixedHeight(36);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
    }
    void display(QString key,const QString& label,bool selected,bool dark,double value) {
        id=key;
        active=selected;
        percent=value;
        setText(label);
        setAccessibleName(label);
        setToolTip(id=="overview"?label+" · 滚轮切换标签":label+" · 右键更换供应商，拖动交换位置，滚轮切换标签");
        mark=symbol(id,QColor(selected?"#ffffff":dark?"#b7b6c6":"#4d5168"),16);
        update();
    }
};

inline void paintGlass(QPainter& p,QRect box,bool dark) {
    p.setRenderHint(QPainter::Antialiasing);
    QRadialGradient halo(54,105,276);
    halo.setColorAt(0,QColor(dark?"#563d60":"#ffe3fc"));
    halo.setColorAt(1,QColor(dark?"#242538":"#ced4ff"));
    p.setBrush(halo);
    p.setPen(dark?QColor(255,255,255,52):QColor(255,255,255,170));
    p.drawRoundedRect(QRectF(box).adjusted(.5,.5,-.5,-.5),10,10);
}

inline QString panelStyle(bool dark) {
    return QString::fromLatin1(R"(
        QWidget { color:%1; background:transparent; font-size:13px; }
        QDialog { background:%5; }
        QDialog QPushButton { padding:6px 12px; text-align:center; background:%3; }
        QDialog QPushButton:hover, QDialog QPushButton:focus { color:white; background:#3478f6; }
        QDialog QLineEdit { min-height:30px; }
        QLabel[role=title], QPushButton#heading, QPushButton#overviewAccount { font-size:14px; font-weight:700; }
        QLabel[role=summary] { padding:0 10px 4px; }
        QLabel[role=figure] { font-size:14px; font-weight:700; }
        QLabel[role=metric] { font-size:12px; }
        QWidget#dailyCost, QLabel[role=note], QPushButton#stamp { font-size:11px; color:%2; }
        QFrame#rule { background:%3; border:0; }
        QPushButton { border:none; border-radius:5px; padding:3px 10px; text-align:left; }
        QPushButton:hover, QPushButton:pressed, QPushButton:focus { color:white; background:#3478f6; }
        QPushButton#heading, QPushButton#stamp { padding:0; }
        QPushButton#stamp { padding-left:18px; min-height:18px; }
        QPushButton#pin, QPushButton#more { padding:0; text-align:center; }
        QPushButton#pin:checked { background:#3478f6; color:white; }
        QPushButton#retry, QPushButton#expand { padding:3px 7px; text-align:center; font-size:12px; background:%3; }
        QPushButton#retry:hover, QPushButton#expand:hover { background:#3478f6; color:white; }
        QPushButton#heading:hover, QPushButton#stamp:hover { color:%4; background:transparent; }
        QPushButton#heading:focus, QPushButton#stamp:focus { border:1px solid %4; background:transparent; color:%1; }
        QPushButton#picker { padding:0 3px; text-align:right; font-size:12px; color:%2; }
        QPushButton#picker:hover, QPushButton#picker:focus { color:white; }
        QScrollArea, QProgressBar { border:0; }
        QScrollBar:vertical { background:transparent; border:0; width:6px; }
        QScrollBar::handle:vertical { border-radius:3px; background:%3; min-height:18px; }
        QScrollBar::sub-line:vertical,QScrollBar::add-line:vertical { height:0; }
        QMenu { background:%5; padding:4px; border:1px solid %3; border-radius:10px; menu-scrollable:1; }
        QMenu::separator { height:1px; background:%3; margin:4px 8px; }
        QMenu::item { padding:7px 25px 7px 24px; border-radius:6px; }
        QMenu::item:checked { background:rgba(52,120,246,43); font-weight:600; }
        QMenu::item:selected { background:#3478f6; color:white; }
        QMenu::item:disabled { color:%2; }
        QLineEdit { padding:0 10px; border:1px solid %3; border-radius:7px; background:%6; selection-background-color:#3478f6; }
        QLineEdit:focus { border:1px solid %4; }
        QFrame#segments { background:%6; border:1px solid %3; border-radius:8px; }
        QPushButton[role=method], QPushButton[role=action] { text-align:center; border-radius:6px; padding:2px; }
        QPushButton[role=method]:checked, QPushButton#confirm { color:white; background:#3478f6; font-weight:600; }
        QPushButton#cancel, QLabel#providerMark { background:%3; border-radius:8px; }
        QPushButton#cancel:hover, QPushButton#confirm:hover { background:#508dfc; color:white; }
        QLabel[role=error] { color:%7; font-size:11px; }
        QToolTip { background:%5; color:%1; border:1px solid %3; }
    )").arg(dark?"#f7f6ff":"#232439",dark?"#c4c3d1":"#555970",
             dark?"rgba(255,255,255,43)":"rgba(28,32,61,36)",dark?"#91baff":"#255fb8",
             dark?"#302f47":"#eaecff",dark?"rgba(12,13,32,96)":"rgba(255,255,255,190)",
             dark?"#ffaca6":"#a32128");
}
}
