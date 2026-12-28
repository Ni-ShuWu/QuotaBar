#pragma once
#include "submenu.h"
#include <QtCore/QTimer>
#include <QtCore/QPointer>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QScreen>
#include <QtWidgets/QMenu>
#include <QtWidgets/QPushButton>
#include <algorithm>
#include <optional>

namespace linux_ui {
// Qt widget and screen coordinates are already in device-independent pixels.
inline QRect menuBounds(QRect work,QRect row,int x,QSize size) {
    const int spare=std::max(0,work.width()-size.width());
    const int margin=std::min(10,spare/2);
    const int left=std::clamp(x-size.width()/2,work.left()+margin,work.left()+spare-margin);
    const int above=row.top()-work.top()-12;
    const int below=work.bottom()-row.bottom()-12;
    const bool down=above<size.height() && below>above;
    size.setHeight(std::clamp(size.height(),1,std::max(1,down?below:above)));
    return {{left,down?row.bottom()+3:row.top()-2-size.height()},size};
}

inline qb::submenu::Rect menuRect(QRect b) {
    return {b.x(),b.y(),b.x()+b.width(),b.y()+b.height()};
}
inline qb::submenu::Point menuPoint(QPoint p) { return {p.x(),p.y()}; }

class FlyMenu final : public QMenu {
    FlyMenu* owner=nullptr;
    QPointer<FlyMenu> child;
    QTimer dwell;
    QPoint start,pending;
    int progress=0;
    bool tracking=false;
    void paintEvent(QPaintEvent* e) override {
        QMenu::paintEvent(e);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        for (auto action:actions()) {
            auto remaining=action->property("remaining");
            if (!remaining.isValid()) continue;
            auto row=actionGeometry(action);
            double n=remaining.toDouble();
            QRectF bar(row.right()-65,row.bottom()-5,40,3);
            p.setBrush(QColor(140,145,170,125));
            p.drawRoundedRect(bar,1.5,1.5);
            p.setBrush(action==activeAction()?QColor("white"):
                QColor(n<10?"#dd645d":n<25?"#d99432":"#48ac86"));
            bar.setWidth(bar.width()*n/100);
            if (n>0) p.drawRoundedRect(bar,1.5,1.5);
        }
    }
    void resetAim() {
        dwell.stop();
        progress=0;
        tracking=false;
    }
    QRect opener() const {
        auto row=owner->actionGeometry(menuAction());
        return {owner->mapToGlobal(row.topLeft()),row.size()};
    }
    void showEvent(QShowEvent* e) override {
        QMenu::showEvent(e);
        if (!owner) return;
        owner->child=this;
        const auto row=opener();
        auto screen=QGuiApplication::screenAt(row.center());
        const auto work=(screen?screen:owner->screen())->availableGeometry();
        const int pad=actions().isEmpty()?5:std::max(0,actionGeometry(actions().first()).top());
        auto pos=qb::submenu::place(menuRect(work),menuRect(owner->geometry()),menuRect(row),
                                    width(),height(),pad,6);
        move(pos.left,pos.top);
    }
    void hideEvent(QHideEvent* e) override {
        resetAim();
        if (owner && owner->child==this) {
            owner->resetAim();
            owner->child=nullptr;
        }
        QMenu::hideEvent(e);
    }
    void enterEvent(QEnterEvent* e) override {
        if (owner) owner->resetAim();
        QMenu::enterEvent(e);
    }
    void leaveEvent(QEvent* e) override {
        resetAim();
        QMenu::leaveEvent(e);
    }
    void mousePressEvent(QMouseEvent* e) override {
        resetAim();
        QMenu::mousePressEvent(e);
    }
    void keyPressEvent(QKeyEvent* e) override {
        resetAim();
        QMenu::keyPressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        auto point=e->globalPosition().toPoint();
        auto hit=actionAt(e->position().toPoint());
        if (child && child->isVisible() && tracking && hit!=child->menuAction() && !e->buttons()) {
            int dx=qb::submenu::progress(menuPoint(start),menuPoint(point),menuRect(child->geometry()),5);
            if (dx>0 && dx+2>=progress) {
                pending=point;
                if (dx>progress) {
                    progress=dx;
                    dwell.start(qb::submenu::dwellMs);
                }
                return;
            }
            if (hit && !hit->isSeparator() && hit->isEnabled()) child->hide();
        }
        resetAim();
        if (hit && hit->menu()) { start=point; tracking=true; }
        QMenu::mouseMoveEvent(e);
    }
public:
    explicit FlyMenu(QWidget* parent=nullptr):QMenu(parent) {
        setAttribute(Qt::WA_TranslucentBackground);
        dwell.setSingleShot(true);
        connect(&dwell,&QTimer::timeout,this,[this]{
            auto hit=actionAt(mapFromGlobal(pending));
            resetAim();
            if (!child || !hit || hit->isSeparator() || !hit->isEnabled() || hit==child->menuAction()) return;
            child->hide();
            setActiveAction(hit);
        });
    }
    FlyMenu* branch(const QString& label) {
        auto item=new FlyMenu(this);
        item->setTitle(label);
        item->owner=this;
        addMenu(item);
        return item;
    }
    void rebuild() {
        resetAim();
        qDeleteAll(findChildren<QMenu*>(QString{},Qt::FindDirectChildrenOnly));
        clear();
    }
};

class MenuButton : public QPushButton {
    std::optional<QPoint> release;
protected:
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button()==Qt::LeftButton) release=e->globalPosition().toPoint();
        QPushButton::mouseReleaseEvent(e);
        release.reset();
    }
    void keyPressEvent(QKeyEvent* e) override {
        switch (e->key()) {
        case Qt::Key_F4: case Qt::Key_Down: case Qt::Key_Return: case Qt::Key_Enter:
            if (!e->isAutoRepeat()) click();
            return;
        default: QPushButton::keyPressEvent(e);
        }
    }
public:
    using QPushButton::QPushButton;
    QRect placement(QSize size) const {
        QRect row(mapToGlobal(QPoint()),this->size());
        auto point=release.value_or(row.topLeft()+QPoint(width()/2,height()/2));
        auto display=QGuiApplication::screenAt(point);
        return menuBounds((display?display:screen())->availableGeometry(),row,point.x(),size);
    }
    void openMenu(QMenu& menu,QAction* current=nullptr) const {
        menu.setMaximumHeight(QWIDGETSIZE_MAX);
        menu.ensurePolished();
        auto pos=placement(menu.sizeHint());
        menu.setMaximumHeight(pos.height());
        menu.popup(pos.topLeft());
        if (current) menu.setActiveAction(current);
        // Qt may align a scrollable menu with the top of the screen while
        // revealing the selected item. Restore the row anchor before painting.
        if (menu.pos()!=pos.topLeft()) menu.move(pos.topLeft());
    }
};
}
