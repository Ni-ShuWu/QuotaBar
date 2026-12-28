#pragma once
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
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

class MenuButton final : public QPushButton {
    std::optional<QPoint> release;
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
