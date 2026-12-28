#include "data.h"
#include <QtCore/QSettings>
#include <QtGui/QPainter>
#include <QtGui/QScreen>
#include <QtGui/QShortcut>
#include <QtWidgets/QApplication>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMenu>
#include <QtWidgets/QProgressBar>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QSystemTrayIcon>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QVBoxLayout>

namespace linux_ui {
struct Account {
    Source source;
    Rows rows;
    qb::Groups groups;
    bool busy=false;
    QTime last;
};

QString pct(double n) {
    return QString::number(n,'f',std::round(n)==n?0:1)+"%";
}

QIcon meterIcon(double percent) {
    QPixmap pix(64,64);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#273050"));
    p.drawRoundedRect(pix.rect(),14,14);
    auto bar=[&](int y,double amount,const char* c) {
        p.setPen(QPen(QColor("#566181"),8,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(14,y,50,y);
        p.setPen(QPen(QColor(c),8,Qt::SolidLine,Qt::RoundCap));
        if (amount>0) p.drawLine(14,y,14+qRound(amount*0.36),y);
    };
    bar(22,percent<0?78:percent,"#7fb7ff");
    bar(42,percent<0?50:percent,"#6ad6a2");
    return QIcon(pix);
}

class Panel final:public QWidget {
    bool demo,docked,dark=false,used=false,hideClaude=false;
    QNetworkAccessManager api;
    QSettings settings;
    QSystemTrayIcon tray;
    QMenu context,options;
    QComboBox picker;
    QScrollArea scroll;
    QLabel hint;
    QTimer timer;
    std::vector<std::shared_ptr<Account>> accounts;

    void save() {
        if (demo) return;
        settings.setValue("dark",dark);
        settings.setValue("used",used);
        settings.setValue("hideClaude",hideClaude);
        settings.remove("accounts");
        settings.beginWriteArray("accounts",int(accounts.size()));
        for (int i=0;i<int(accounts.size());++i) {
            settings.setArrayIndex(i);
            settings.setValue("service",accounts[i]->source.key);
            settings.setValue("file",accounts[i]->source.path);
        }
        settings.endArray();
        settings.sync();
    }
    void append(Source src) {
        for (auto& a:accounts) if (a->source==src) return;
        auto account=std::make_shared<Account>();
        account->source=src;
        accounts.push_back(account);
        picker.addItem(src.title());
    }
    void add(Source src) {
        append(src);
        for (int i=0;i<int(accounts.size());++i)
            if (accounts[i]->source==src) {
                picker.setCurrentIndex(i+1);
                query(accounts[i]);
                break;
            }
        save();
    }
    void load() {
        if (demo) {
            append({"codex",{}});
            append({"antigravity",{}});
            return;
        }
        dark=settings.value("dark",palette().window().color().lightness()<128).toBool();
        used=settings.value("used",false).toBool();
        hideClaude=settings.value("hideClaude",false).toBool();
        bool first=!settings.contains("accounts/size");
        int count=std::clamp(settings.beginReadArray("accounts"),0,256);
        for (int i=0;i<count;++i) {
            settings.setArrayIndex(i);
            append({settings.value("service").toString(),settings.value("file").toString()});
        }
        settings.endArray();
        if (first) append({"codex",{}});
    }
    void theme() {
        const char* base=dark?"#29283e":"#efefff";
        const char* ink=dark?"#f4f4ff":"#242643";
        const char* dim=dark?"#c1c0d6":"#575b76";
        const char* raised=dark?"#393956":"#ffffff";
        const char* track=dark?"#575674":"#d1d7eb";
        const char* style=R"(
            QWidget { background:%1; color:%2; font-size:13px; }
            QLabel[role=title] { font-size:14px; font-weight:600; }
            QLabel[role=note] { font-size:12px; color:%3; }
            QPushButton,QToolButton,QComboBox { background:%4; border-radius:6px; padding:7px; }
            QToolButton::menu-indicator { width:0px; }
            QComboBox QAbstractItemView { selection-background-color:#3478f6; selection-color:white; }
            QPushButton:hover,QToolButton:hover { background:#3478f6; color:white; }
            QScrollArea { border:0; }
            QProgressBar { background:%5; border:0; border-radius:3px; }
            QProgressBar::chunk { background:#49b18b; border-radius:3px; }
            QMenu { padding:4px; }
            QMenu::item { padding:6px 24px; }
            QMenu::item:selected { background:#3478f6; color:white; border-radius:4px; }
            QMenu::item:disabled { color:%3; }
        )";
        auto css=QString::fromLatin1(style).arg(base,ink,dim,raised,track);
        setStyleSheet(css);
        context.setStyleSheet(css);
        options.setStyleSheet(css);
    }
    void fillMenu(QMenu& menu,bool fromTray) {
        qDeleteAll(menu.findChildren<QMenu*>(QString{},Qt::FindDirectChildrenOnly));
        menu.clear();
        if (fromTray) menu.addAction("显示额度",this,[this]{open();});
        menu.addAction("立即刷新",this,[this]{refresh();});
        auto check=[this,&menu](const char* label,bool& flag,auto apply) {
            auto action=menu.addAction(label);
            action->setCheckable(true);
            action->setChecked(flag);
            connect(action,&QAction::triggered,this,[this,&flag,apply](bool on){
                flag=on;
                save();
                apply();
            });
        };
        check("深色外观",dark,[this]{theme();});
        check("显示已用额度",used,[this]{render();});
        check("Antigravity · 隐藏 Claude 额度",hideClaude,[this]{
            for (auto& a:accounts) if (!a->groups.empty())
                a->rows=single(a->source,usageData(a->groups,hideClaude));
            render();
        });
        if (!demo) {
            menu.addSeparator();
            auto more=menu.addMenu("添加账号");
            more->addAction("Codex · 默认登录",this,[this]{add({"codex",{}});});
            more->addAction("Codex · 登录目录…",this,[this]{
                auto path=QFileDialog::getExistingDirectory(this,"选择包含 auth.json 的 Codex 目录");
                if (!path.isEmpty()) add({"codex",path});
            });
            more->addAction("Antigravity · 当前 agy 登录",this,[this]{add({"antigravity",{}});});
            more->addAction("Claude Code · 当前登录",this,[this]{add({"claude","local"});});
            more->addAction("CodexBar · 本地报告…",this,[this]{
                auto path=QFileDialog::getOpenFileName(this,"选择 CodexBar JSON 报告",{},"JSON (*.json)");
                if (!path.isEmpty()) add({"report",path});
            });
            more->addSeparator();
            for (auto& s:qb::services) {
                auto title=QString::fromUtf8(s.name)+" · "+s.env;
                more->addAction(title,this,[this,key=QString::fromUtf8(s.id)]{add({key,{}});});
            }
            auto remove=menu.addMenu("移除监控");
            remove->setEnabled(!accounts.empty());
            for (int i=0;i<int(accounts.size());++i) {
                auto label=accounts[i]->source.title().replace("&","&&");
                remove->addAction(label,this,[this,a=accounts[i]]{
                    auto it=std::find(accounts.begin(),accounts.end(),a);
                    if (it==accounts.end()) return;
                    int index=int(it-accounts.begin());
                    picker.setCurrentIndex(0);
                    accounts.erase(it);
                    picker.removeItem(index+1);
                    save();
                    render();
                });
            }
        }
        menu.addSeparator();
        menu.addAction("退出 QuotaBar",qApp,&QCoreApplication::quit);
    }
    void query(const std::shared_ptr<Account>& a) {
        if (a->busy) return;
        a->busy=true;
        auto complete=[this,a](Rows rows) {
            a->rows=std::move(rows);
            a->busy=false;
            a->last=QTime::currentTime();
            render();
        };
        auto& src=a->source;
        if (demo) {
            auto now=QDateTime::currentSecsSinceEpoch();
            qb::Groups groups={{"",{{},{97,now+521280},nullptr,L"Pro"},{}}};
            if (src.key=="antigravity")
                a->groups=groups={{"Gemini",{{68,now+7300},{84,now+325800}},{}},{"Claude",{{39,now+1800},{72,now+325800}},{}}};
            complete(single(src,usageData(groups,hideClaude)));
        } else if (src.key=="report") {
            auto raw=limitedFile(src.path,16*bodyLimit);
            auto rows=qb::decodeCodexBar(view(raw));
            if (rows.empty()) rows=failed(src,"请检查 CodexBar JSON 报告及读取权限");
            complete(std::move(rows));
        } else if (src.key=="antigravity") {
            (new AgyJob(this,[this,a,complete](qb::Groups groups) {
                a->groups=std::move(groups);
                complete(a->groups.empty()?failed(a->source,"请安装 agy 1.5.22+ 并登录，然后刷新"):
                         single(a->source,usageData(a->groups,hideClaude)));
            }))->start();
        } else fetchHttp(api,src,complete);
    }
    void refresh() {
        for (auto& a:accounts) query(a);
        render();
    }
    void render() {
        int before=scroll.verticalScrollBar()->value();
        auto body=new QWidget;
        auto v=new QVBoxLayout(body);
        v->setContentsMargins(2,0,8,0);
        v->setSpacing(5);
        auto label=[v](const QString& s,const char* role="body") {
            auto line=new QLabel;
            line->setTextFormat(Qt::PlainText);
            line->setText(s);
            line->setProperty("role",role);
            line->setWordWrap(true);
            v->addWidget(line);
        };
        double lowest=-1;
        int busy=0;
        QTime last;
        int selected=picker.currentIndex()-1;
        if (accounts.empty()) label("请从菜单添加账号。");
        for (int i=0;i<int(accounts.size());++i) {
            if (selected>=0 && i!=selected) continue;
            auto& a=*accounts[i];
            if (a.busy) ++busy;
            if (a.last>last) last=a.last;
            if (a.rows.empty()) label(a.source.title()+" · 正在刷新…");
            for (auto& row:a.rows) {
                auto& data=row.data;
                auto title=QString::fromStdString(row.name);
                if (!row.account.empty()) title+=" · "+QString::fromStdString(row.account);
                if (!data.plan.empty()) title+="   "+QString::fromStdString(data.plan);
                v->addSpacing(6);
                label(title,"title");
                if (data.captured>0)
                    label("快照 · "+QDateTime::fromSecsSinceEpoch(data.captured).toString("MM/dd HH:mm"),"note");
                if (!data.error.empty()) label(QString::fromStdString(data.error),"note");
                bool any=false;
                for (auto& m:data.metrics) {
                    auto line=QString::fromStdString(m.label);
                    if (hideClaude && row.id=="antigravity" && a.source.key=="report" &&
                        line.contains("claude",Qt::CaseInsensitive)) continue;
                    any=true;
                    bool valid=m.remaining>=0 && m.remaining<=100;
                    double amount=used?100-m.remaining:m.remaining;
                    if (valid) {
                        line+="     "+pct(amount);
                        if (lowest<0 || m.remaining<lowest) lowest=m.remaining;
                    }
                    if (!m.text.empty()) line+="   "+QString::fromStdString(m.text);
                    label(line);
                    if (valid) {
                        auto bar=new QProgressBar;
                        bar->setRange(0,1000);
                        bar->setValue(qRound(amount*10));
                        bar->setTextVisible(false);
                        bar->setFixedHeight(6);
                        bar->setAccessibleName(line);
                        v->addWidget(bar);
                    }
                    if (m.reset>0) label(QDateTime::fromSecsSinceEpoch(m.reset).toString("MM/dd HH:mm")+" 重置","note");
                }
                if (!any && !data.metrics.empty()) label("Claude 额度已隐藏","note");
            }
        }
        v->addStretch();
        scroll.setWidget(body);
        scroll.verticalScrollBar()->setValue(before);
        QString status=demo?"离线演示":busy?"正在刷新…":last.isValid()?last.toString("HH:mm")+" 已刷新":"暂无账号";
        hint.setText(status+(used?"  ·  已用额度":"  ·  剩余额度"));
        double value=used && lowest>=0?100-lowest:lowest;
        tray.setToolTip("QuotaBar · "+hint.text()+(value<0?QString{}:" "+pct(value)));
        tray.setIcon(meterIcon(value));
    }
    void open() {
        if (docked) {
            auto icon=tray.geometry();
            auto anchor=icon.isValid()?icon.center():QCursor::pos();
            auto screen=QGuiApplication::screenAt(anchor);
            auto work=(screen?screen:QGuiApplication::primaryScreen())->availableGeometry();
            resize(std::min(352,work.width()),std::min(540,work.height()));
            int x=std::clamp(anchor.x()-width()/2,work.left(),work.right()+1-width());
            int y=anchor.y()<=work.top()?work.top():work.bottom()+1-height();
            if (anchor.x()<work.left() || anchor.x()>work.right())
                y=std::clamp(anchor.y()-height()/2,work.top(),work.bottom()+1-height());
            move(x,y);
        }
        show();
        raise();
        activateWindow();
    }
public:
    explicit Panel(bool offline):demo(offline),docked(QSystemTrayIcon::isSystemTrayAvailable()) {
        setWindowTitle("QuotaBar");
        setWindowIcon(meterIcon(-1));
        if (docked) setWindowFlags(Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint);
        resize(352,540);
        auto layout=new QVBoxLayout(this);
        auto header=new QHBoxLayout;
        auto refreshBtn=new QPushButton("刷新");
        auto menuBtn=new QToolButton;
        menuBtn->setText("菜单");
        menuBtn->setPopupMode(QToolButton::InstantPopup);
        menuBtn->setMenu(&options);
        header->addWidget(&picker,1);
        header->addWidget(refreshBtn);
        header->addWidget(menuBtn);
        hint.setProperty("role","note");
        layout->addLayout(header);
        layout->addWidget(&hint);
        scroll.setWidgetResizable(true);
        scroll.setFrameShape(QFrame::NoFrame);
        scroll.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        layout->addWidget(&scroll,1);
        picker.addItem("账号总览");
        picker.setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        load();
        theme();
        connect(&picker,&QComboBox::currentIndexChanged,this,[this]{render(); scroll.verticalScrollBar()->setValue(0);});
        connect(&context,&QMenu::aboutToShow,this,[this]{fillMenu(context,true);});
        connect(&options,&QMenu::aboutToShow,this,[this]{fillMenu(options,false);});
        connect(refreshBtn,&QPushButton::clicked,this,[this]{refresh();});
        connect(new QShortcut(QKeySequence::Refresh,this),&QShortcut::activated,this,[this]{refresh();});
        connect(new QShortcut(Qt::Key_Escape,this),&QShortcut::activated,this,[this]{if (docked) hide();});
        connect(&tray,&QSystemTrayIcon::activated,this,[this](auto reason) {
            if (reason==QSystemTrayIcon::Trigger) isVisible()?hide():open();
        });
        connect(&timer,&QTimer::timeout,this,[this]{refresh();});
        refresh();
        if (docked) {
            qApp->setQuitOnLastWindowClosed(false);
            fillMenu(context,true);
            tray.setContextMenu(&context);
            tray.show();
        }
        timer.start(300000);
        if (!docked || demo) open();
    }
    bool event(QEvent* e) override {
        if (e->type()==QEvent::WindowDeactivate && docked)
            QTimer::singleShot(0,this,[this]{
                if (!isActiveWindow() && !QApplication::activePopupWidget() && !QApplication::activeModalWidget()) hide();
            });
        return QWidget::event(e);
    }
    bool selfTest() {
        QTemporaryDir home;
        if (!home.isValid()) return false;
        auto fixture=[&](const QString& name,const QByteArray& json) {
            QFile file(home.filePath(name));
            return file.open(QIODevice::WriteOnly) && file.write(json)==json.size();
        };
        QNetworkRequest request;
        if (!fixture("auth.json",R"({"tokens":{"access_token":"demo","account_id":"sample"}})") ||
            !codexAuth(home.path(),request) || request.rawHeader("Authorization")!="Bearer demo" ||
            request.rawHeader("ChatGPT-Account-Id")!="sample") return false;
        if (!fixture("auth.json",R"({"tokens":{"access_token":"bad\nheader"}})") ||
            codexAuth(home.path(),request)) return false;
        if (!fixture(".credentials.json",R"({"claudeAiOauth":{"accessToken":"demo"}})") ||
            claudeCodeToken(home.path())!="demo") return false;
        if (picker.count()!=3 || !isVisible() || !scroll.widget() || tray.icon().isNull() || grab().isNull()) return false;
        picker.setCurrentIndex(1);
        if (scroll.widget()->findChildren<QProgressBar*>().size()!=1) return false;
        picker.setCurrentIndex(2);
        if (scroll.widget()->findChildren<QProgressBar*>().size()!=4) return false;
        hideClaude=true;
        refresh();
        if (scroll.widget()->findChildren<QProgressBar*>().size()!=2) return false;
        used=true;
        picker.setCurrentIndex(0);
        return scroll.widget()->findChildren<QProgressBar*>().size()==3;
    }
};
}

int main(int argc,char** argv) {
    QApplication app(argc,argv);
    QCoreApplication::setOrganizationName("QuotaBar");
    QCoreApplication::setApplicationName("QuotaBar");
    bool test=app.arguments().contains("--self-test");
    bool demo=test || app.arguments().contains("--demo");
    linux_ui::Panel panel(demo);
    if (test) return panel.selfTest()?0:1;
    return app.exec();
}
