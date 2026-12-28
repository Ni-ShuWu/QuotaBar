#pragma once
#include <QtCore/QAbstractNativeEventFilter>
#include <QtCore/QLockFile>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeySequence>
#include <QtGui/qguiapplication_platform.h>
#include <QtNetwork/QLocalServer>
#include <QtNetwork/QLocalSocket>
#include <cstdlib>
#include <functional>
#include <memory>
#if QT_CONFIG(xcb)
#include <xcb/xcb.h>
#endif

namespace linux_ui {
// X11 accepts passive key grabs. Other compositors can bind "quotabar
// --toggle" in their shortcut settings. The per-user socket only carries a
// wake-up, never a command string, account identifier or credential.
class GlobalHotkey final:public QAbstractNativeEventFilter {
    std::unique_ptr<QLockFile> lock;
    QLocalServer server;
    static QString endpoint() {
        auto runtime=QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        return runtime.isEmpty()?QString{}:runtime+"/quotabar-toggle";
    }
#if QT_CONFIG(xcb)
    struct Grab {
        xcb_connection_t* connection=nullptr;
        xcb_window_t root=0;
        xcb_keycode_t code=0;
        uint16_t mods=0,locks=XCB_MOD_MASK_LOCK;
        bool operator==(const Grab&) const=default;
        void release() const {
            if (!code) return;
            for (int bits=locks;;bits=(bits-1)&locks) {
                xcb_ungrab_key(connection,code,root,mods|bits);
                if (!bits) break;
            }
            xcb_flush(connection);
        }
        // Resolve the physical key and Num/Scroll Lock modifiers from this
        // server's keyboard map. Caps Lock must not change the shortcut.
        bool resolve(xcb_keysym_t target) {
            auto setup=xcb_get_setup(connection);
            if (!setup || !setup->roots_len) return false;
            root=xcb_setup_roots_iterator(setup).data->root;
            int first=setup->min_keycode,count=setup->max_keycode-first+1;
            auto keys=xcb_get_keyboard_mapping(connection,first,count);
            auto mapping=xcb_get_keyboard_mapping_reply(connection,keys,nullptr);
            if (!mapping) return false;
            auto symbols=xcb_get_keyboard_mapping_keysyms(mapping);
            auto modifiers=xcb_get_modifier_mapping_reply(connection,xcb_get_modifier_mapping(connection),nullptr);
            for (int i=0;i<count;++i) for (int j=0;j<mapping->keysyms_per_keycode;++j) {
                auto sym=symbols[i*mapping->keysyms_per_keycode+j];
                if (sym==target && !code) code=first+i;
                if (!modifiers || (sym!=0xff7f && sym!=0xff14)) continue;
                auto codes=xcb_get_modifier_mapping_keycodes(modifiers);
                for (int n=0;n<8*modifiers->keycodes_per_modifier;++n)
                    if (codes[n]==first+i) locks|=1<<(n/modifiers->keycodes_per_modifier);
            }
            std::free(mapping);
            std::free(modifiers);
            locks&=~mods;
            return code;
        }
    } grab;
    xcb_timestamp_t last=0;
#endif
    bool nativeEventFilter(const QByteArray& type,void* message,qintptr*) override {
#if QT_CONFIG(xcb)
        if (!grab.code || type!="xcb_generic_event_t") return false;
        auto e=static_cast<xcb_key_press_event_t*>(message);
        if (e->response_type!=XCB_KEY_PRESS || e->detail!=grab.code ||
            e->event!=grab.root || (e->state&0xff&~grab.locks)!=grab.mods) return false;
        // Auto-repeat must not continually toggle the panel.
        if (!last || e->time-last>600) QTimer::singleShot(0,&server,[this]{if (activated) activated();});
        last=e->time;
        return true;
#else
        return false;
#endif
    }
public:
    std::function<void()> activated;
    ~GlobalHotkey() override { set({}); }
    QString set(const QKeySequence& keys) {
#if QT_CONFIG(xcb)
        if (keys.isEmpty()) {
            if (grab.code) {
                qGuiApp->removeNativeEventFilter(this);
                grab.release();
                grab={};
            }
            return {};
        }
        if (QGuiApplication::platformName()=="xcb") {
            auto native=qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
            Grab next;
            if (!native || !(next.connection=native->connection())) return "无法连接 X11。";
            auto mods=keys[0].keyboardModifiers();
            if (keys.count()!=1 || !(mods&(Qt::ControlModifier|Qt::AltModifier|Qt::MetaModifier)) ||
                (mods&Qt::KeypadModifier)) return "请使用 Ctrl、Alt 或 Super 加一个主键。";
            if (mods&Qt::ControlModifier) next.mods|=XCB_MOD_MASK_CONTROL;
            if (mods&Qt::AltModifier) next.mods|=XCB_MOD_MASK_1;
            if (mods&Qt::ShiftModifier) next.mods|=XCB_MOD_MASK_SHIFT;
            if (mods&Qt::MetaModifier) next.mods|=XCB_MOD_MASK_4;
            int key=keys[0].key();
            if (key>=Qt::Key_F1 && key<=Qt::Key_F12) key=0xffbe + key-Qt::Key_F1;
            else if (!((key>='A' && key<='Z') || (key>='0' && key<='9')))
                return "主键支持字母、数字和 F1–F12。";
            if (!next.resolve(key)) return "当前键盘布局中没有这个按键。";
            if (grab==next) return {};
            // Retain the old shortcut when any lock combination conflicts.
            for (int bits=next.locks;;bits=(bits-1)&next.locks) {
                auto cookie=xcb_grab_key_checked(next.connection,0,next.root,next.mods|bits,next.code,
                    XCB_GRAB_MODE_ASYNC,XCB_GRAB_MODE_ASYNC);
                if (auto error=xcb_request_check(next.connection,cookie)) {
                    std::free(error);
                    next.release();
                    return "快捷键已被占用或桌面拒绝注册，请换一个组合。";
                }
                if (!bits) break;
            }
            if (!grab.code) qGuiApp->installNativeEventFilter(this);
            grab.release();
            grab=next;
            last=0;
            return {};
        }
#endif
        return keys.isEmpty()?QString{}:QString("请在桌面的自定义快捷键设置中绑定 quotabar --toggle。");
    }
    bool listen() {
        auto name=endpoint();
        if (server.isListening()) return true;
        if (name.isEmpty()) return false;
        lock=std::make_unique<QLockFile>(name+".lock");
        lock->setStaleLockTime(0);
        if (!lock->tryLock()) return false;
        QLocalServer::removeServer(name);
        server.setSocketOptions(QLocalServer::UserAccessOption);
        if (!server.listen(name)) return false;
        QObject::connect(&server,&QLocalServer::newConnection,&server,[this] {
            while (auto socket=server.nextPendingConnection()) {
                socket->disconnectFromServer();
                socket->deleteLater();
                if (activated) activated();
            }
        });
        return true;
    }
    static int toggle() {
        auto name=endpoint();
        QLocalSocket socket;
        if (!name.isEmpty()) {
            socket.connectToServer(name);
            if (socket.waitForConnected(1000)) return 0;
        }
        qWarning("请先启动当前用户会话中的 QuotaBar。");
        return 1;
    }
};
}
