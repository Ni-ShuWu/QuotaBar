#include "data.h"
#include "usage_ui.h"
#include "menu_ui.h"
#include "demo_cost.h"
#include <QtCore/QSettings>
#include <QtCore/QThreadPool>
#include <QtGui/QActionGroup>
#include <QtGui/QPainter>
#include <QtGui/QScreen>
#include <QtGui/QShortcut>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMenu>
#include <QtWidgets/QProgressBar>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QSystemTrayIcon>
#include <QtWidgets/QVBoxLayout>

namespace linux_ui {
struct Account {
    Source source;
    Rows rows;
    qb::Groups groups;
    QByteArray identity;
    qb::PaceHistory history;
    std::shared_ptr<qb::CostScanner> scanner;
    std::optional<qb::CostSummary> costs;
    bool scanning=false;
    bool busy=false;
    QTime last;
};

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
    bool localCosts=true,hover=false;
    int workdays=0;
    QNetworkAccessManager api;
    QSettings settings;
    QSystemTrayIcon tray;
    QMenu context,options{this},providers{this},switcher{this};
    MenuButton picker,addButton{"添加账号"},settingsButton{"设置"};
    int selected=-1;
    QScrollArea scroll;
    QLabel hint;
    QTimer timer,minute;
    QPoint anchor;
    std::vector<std::shared_ptr<Account>> accounts;
    QThreadPool pool;

    void save() {
        if (demo) return;
        settings.setValue("dark",dark);
        settings.setValue("used",used);
        settings.setValue("hideClaude",hideClaude);
        settings.setValue("localCosts",localCosts);
        settings.setValue("highlightOnHover",hover);
        settings.setValue("workdays",workdays);
        settings.remove("accounts");
        settings.beginWriteArray("accounts",int(accounts.size()));
        for (int i=0;i<int(accounts.size());++i) {
            settings.setArrayIndex(i);
            settings.setValue("service",accounts[i]->source.key);
            settings.setValue("file",accounts[i]->source.path);
            if (accounts[i]->source.key=="codex" && !accounts[i]->identity.isEmpty()) {
                settings.setValue("identity",accounts[i]->identity);
                settings.setValue("pace",QByteArray::fromStdString(accounts[i]->history.encode()));
            }
        }
        settings.endArray();
        settings.sync();
    }
    void append(Source src) {
        for (auto& a:accounts) if (a->source==src) return;
        auto account=std::make_shared<Account>();
        account->source=src;
        accounts.push_back(account);
    }
    void add(Source src) {
        append(src);
        for (int i=0;i<int(accounts.size());++i)
            if (accounts[i]->source==src) {
                selectAccount(i);
                query(accounts[i]);
                break;
            }
        save();
    }
    void load() {
        if (demo) {
            append({"codex",{}});
            append({"antigravity",{}});
            selected=0;
            dark=true;
            return;
        }
        dark=settings.value("dark",palette().window().color().lightness()<128).toBool();
        used=settings.value("used",false).toBool();
        hideClaude=settings.value("hideClaude",false).toBool();
        localCosts=settings.value("localCosts",true).toBool();
        hover=settings.value("highlightOnHover",false).toBool();
        workdays=settings.value("workdays",0).toInt();
        if (workdays<4 || workdays>7) workdays=0;
        bool first=!settings.contains("accounts/size");
        int count=std::clamp(settings.beginReadArray("accounts"),0,256);
        for (int i=0;i<count;++i) {
            settings.setArrayIndex(i);
            auto prior=accounts.size();
            append({settings.value("service").toString(),settings.value("file").toString()});
            if (accounts.size()>prior && accounts.back()->source.key=="codex") {
                accounts.back()->identity=settings.value("identity").toByteArray();
                accounts.back()->history.decode(view(settings.value("pace").toByteArray()));
            }
        }
        settings.endArray();
        if (first) append({"codex",{}});
    }
    void theme() {
        const char* base=dark?"#29283e":"#efefff";
        const char* ink=dark?"#f4f4ff":"#242643";
        const char* dim=dark?"#c1c0d6":"#575b76";
        const char* raised=dark?"#393956":"#ffffff";
        const char* style=R"(
            QWidget { background:%1; color:%2; font-size:13px; }
            QLabel[role=title] { font-size:15px; font-weight:600; }
            QLabel[role=figure] { font-size:16px; font-weight:700; }
            QLabel[role=metric] { font-size:12px; font-weight:600; }
            QWidget#dailyCost { font-size:11px; font-weight:600; background:transparent; }
            QLabel[role=note] { font-size:12px; color:%3; }
            QPushButton { background:%4; border-radius:6px; padding:7px; }
            QPushButton:hover,QPushButton:pressed { background:#3478f6; color:white; }
            QPushButton:focus { border:1px solid #6399ff; padding:6px; }
            QScrollArea { border:0; }
            QProgressBar { background:transparent; border:0; }
            QMenu { padding:4px; border:1px solid %4; menu-scrollable:1; }
            QMenu::separator { height:1px; background:%4; margin:4px 8px; }
            QMenu::item { padding:6px 24px; }
            QMenu::item:selected { background:#3478f6; color:white; border-radius:4px; }
            QMenu::item:disabled { color:%3; }
        )";
        auto css=QString::fromLatin1(style).arg(base,ink,dim,raised);
        setStyleSheet(css);
        context.setStyleSheet(css);
    }
    void selectAccount(int index) {
        if (selected==index) return;
        selected=index;
        render();
        scroll.verticalScrollBar()->setValue(0);
    }
    void switchAccount() {
        switcher.clear();
        QAction* current=nullptr;
        for (int i=-1;i<int(accounts.size());++i) {
            QString name=i<0?QString("账号总览"):accounts[i]->source.title();
            auto label=picker.fontMetrics().elidedText(name,Qt::ElideMiddle,280);
            auto action=switcher.addAction(label.replace("&","&&"),this,[this,i]{selectAccount(i);});
            action->setCheckable(true);
            action->setChecked(i==selected);
            if (i==selected) current=action;
        }
        picker.openMenu(switcher,current);
    }
    void fillAdd(QMenu& menu) {
        menu.addAction("Codex · 默认登录",this,[this]{add({"codex",{}});});
        menu.addAction("Codex · 登录目录…",this,[this]{
            auto path=QFileDialog::getExistingDirectory(this,"选择包含 auth.json 的 Codex 目录");
            if (!path.isEmpty()) add({"codex",path});
        });
        menu.addAction("Antigravity · 当前 agy 登录",this,[this]{add({"antigravity",{}});});
        menu.addAction("Claude Code · 当前登录",this,[this]{add({"claude","local"});});
        menu.addAction("CodexBar · 本地报告…",this,[this]{
            auto path=QFileDialog::getOpenFileName(this,"选择 CodexBar JSON 报告",{},"JSON (*.json)");
            if (!path.isEmpty()) add({"report",path});
        });
        menu.addSeparator();
        for (auto& s:qb::services) {
            auto title=QString::fromUtf8(s.name)+" · "+s.env;
            menu.addAction(title,this,[this,key=QString::fromUtf8(s.id)]{add({key,{}});});
        }
        if (demo) {
            for (auto action:menu.actions()) action->setEnabled(false);
            menu.insertAction(menu.actions().first(),new QAction("离线演示 · 仅预览", &menu));
        }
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
        check("悬停高亮额度区域",hover,[this]{render();});
        check("Codex · 本地费用与 tokens",localCosts,[this]{
            for (auto& a:accounts) {
                if (a->source.key!="codex") continue;
                if (localCosts) updateCosts(a);
                else {
                    a->scanner.reset();
                    a->costs.reset();
                    a->scanning=false;
                }
            }
            render();
        });
        auto pacing=menu.addMenu("每周额度预测");
        auto choices=new QActionGroup(pacing);
        for (auto days:{0,4,5,6,7}) {
            auto action=pacing->addAction(days?QString("每周 %1 天").arg(days):QString("自动 · 优先参考历史"));
            action->setCheckable(true);
            action->setChecked(workdays==days);
            choices->addAction(action);
            connect(action,&QAction::triggered,this,[this,days]{
                workdays=days;
                save();
                render();
            });
        }
        check("Antigravity · 隐藏 Claude 额度",hideClaude,[this]{
            for (auto& a:accounts) if (!a->groups.empty())
                a->rows=single(a->source,usageData(a->groups,hideClaude));
            render();
        });
        if (!demo) {
            menu.addSeparator();
            if (fromTray) fillAdd(*menu.addMenu("添加账号"));
            auto remove=menu.addMenu("移除监控");
            remove->setEnabled(!accounts.empty());
            for (int i=0;i<int(accounts.size());++i) {
                auto label=accounts[i]->source.title().replace("&","&&");
                remove->addAction(label,this,[this,a=accounts[i]]{
                    auto it=std::find(accounts.begin(),accounts.end(),a);
                    if (it==accounts.end()) return;
                    selected=-1;
                    accounts.erase(it);
                    save();
                    render();
                });
            }
        }
        menu.addSeparator();
        menu.addAction("退出 QuotaBar",qApp,&QCoreApplication::quit);
    }
    void updateCosts(const std::shared_ptr<Account>& a) {
        if (a->source.key!="codex" || std::find(accounts.begin(),accounts.end(),a)==accounts.end()) return;
        if (demo) {
            if (localCosts) a->costs=qb::demoCosts();
            return;
        }
        int64_t reset=0;
        for (auto& row:a->rows) for (auto& m:row.data.metrics) if (m.minutes==10080) {
            reset=m.reset;
            if (!a->identity.isEmpty() && a->history.observe({m.remaining,reset},QDateTime::currentSecsSinceEpoch())) save();
        }
        if (!localCosts || a->scanning) return;
        a->scanning=true;
        if (!a->scanner) a->scanner=std::make_shared<qb::CostScanner>();
        auto home=codexHome(a->source.path).toStdString();
        pool.start([this,a,scanner=a->scanner,home,reset] {
            qb::CostSummary data;
            try { data=scanner->scan(home,QDateTime::currentSecsSinceEpoch(),reset); }
            catch (const std::exception&) { data.partial=true; }
            QMetaObject::invokeMethod(this,[this,a,scanner,data=std::move(data)] {
                if (a->scanner!=scanner || std::find(accounts.begin(),accounts.end(),a)==accounts.end()) return;
                a->scanning=false;
                a->costs=data;
                render();
            },Qt::QueuedConnection);
        });
    }
    void query(const std::shared_ptr<Account>& a) {
        if (a->busy) return;
        a->busy=true;
        auto complete=[this,a](Rows rows) {
            a->rows=std::move(rows);
            a->busy=false;
            a->last=QTime::currentTime();
            updateCosts(a);
            render();
        };
        auto& src=a->source;
        if (demo) {
            auto now=QDateTime::currentSecsSinceEpoch();
            qb::Groups groups={{"",{{},{56,now+604800-27249},nullptr,L"Pro"},{}}};
            groups.front().usage.subscription.expiresAt=QDateTime(QDate(2027,1,14),QTime(12,0)).toSecsSinceEpoch();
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
        } else fetchHttp(api,src,complete,[a](QByteArray identity){
            if (identity==a->identity) return;
            a->identity=identity;
            a->history={};
        });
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
        const auto name=selected<0?QString("账号总览"):accounts[selected]->source.title();
        picker.setText(picker.fontMetrics().elidedText(name,Qt::ElideMiddle,112).replace("&","&&")+"  ▾");
        picker.setToolTip(name);
        auto now=QDateTime::currentSecsSinceEpoch();
        if (accounts.empty()) label("请点击「添加账号」。");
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
                auto card=new QuotaCard(hover);
                bool any=false;
                for (auto& m:data.metrics) {
                    auto line=QString::fromStdString(m.label);
                    if (hideClaude && row.id=="antigravity" && a.source.key=="report" &&
                        line.contains("claude",Qt::CaseInsensitive)) continue;
                    any=true;
                    bool valid=m.remaining>=0 && m.remaining<=100;
                    if (valid && (lowest<0 || m.remaining<lowest)) lowest=m.remaining;
                    card->addMetric(m,used,workdays,a.source.key=="codex"?&a.history:nullptr,now);
                }
                if (!any && !data.metrics.empty()) label("Claude 额度已隐藏","note");
                card->subscription(data.subscription);
                if (a.costs) card->costs(*a.costs);
                if (card->layout()->count()) v->addWidget(card);
                else delete card;
                if (a.scanning && !a.costs) label("正在汇总本地用量…","note");
                else if (a.costs && a.costs->partial && a.costs->latest.date.empty())
                    label("部分本地用量无法读取。","note");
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
        if (isVisible() && (docked || demo)) fit();
    }
    void fit() {
        layout()->activate();
        auto content=scroll.widget()->layout();
        int desired=content->totalHeightForWidth(scroll.width());
        if (desired<0) desired=content->totalSizeHint().height();
        int panelHeight=std::clamp(height()-scroll.height()+desired+2,180,650);
        auto display=docked?QGuiApplication::screenAt(anchor):screen();
        auto work=(display?display:QGuiApplication::primaryScreen())->availableGeometry();
        resize(std::min(366,work.width()),std::min(panelHeight,work.height()));
        if (docked) {
            int x=std::clamp(anchor.x()-width()/2,work.left(),std::max(work.left(),work.right()+1-width()));
            int y=anchor.y()<=work.top()?work.top():work.bottom()+1-height();
            if (anchor.x()<work.left() || anchor.x()>work.right())
                y=std::clamp(anchor.y()-height()/2,work.top(),std::max(work.top(),work.bottom()+1-height()));
            move(x,y);
        }
    }
    void open() {
        auto icon=tray.geometry();
        anchor=icon.isValid()?icon.center():QCursor::pos();
        render();
        if (docked || demo) fit();
        show();
        if (docked || demo) fit();
        raise();
        activateWindow();
    }
public:
    explicit Panel(bool offline):demo(offline),docked(QSystemTrayIcon::isSystemTrayAvailable()) {
        pool.setMaxThreadCount(1);
        setWindowTitle("QuotaBar");
        setWindowIcon(meterIcon(-1));
        if (docked) setWindowFlags(Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint);
        resize(366,580);
        auto layout=new QVBoxLayout(this);
        auto header=new QHBoxLayout;
        auto refreshBtn=new QPushButton("刷新");
        picker.setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        picker.setMinimumWidth(60);
        picker.setAccessibleName("切换账号");
        header->addWidget(&picker,1);
        header->addWidget(refreshBtn);
        header->addWidget(&addButton);
        header->addWidget(&settingsButton);
        hint.setProperty("role","note");
        layout->addLayout(header);
        layout->addWidget(&hint);
        scroll.setWidgetResizable(true);
        scroll.setFrameShape(QFrame::NoFrame);
        scroll.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        layout->addWidget(&scroll,1);
        load();
        theme();
        connect(&picker,&QPushButton::clicked,this,[this]{switchAccount();});
        connect(&addButton,&QPushButton::clicked,this,[this]{
            providers.clear();
            fillAdd(providers);
            addButton.openMenu(providers);
        });
        connect(&settingsButton,&QPushButton::clicked,this,[this]{
            fillMenu(options,false);
            settingsButton.openMenu(options);
        });
        connect(&context,&QMenu::aboutToShow,this,[this]{fillMenu(context,true);});
        connect(refreshBtn,&QPushButton::clicked,this,[this]{refresh();});
        connect(new QShortcut(QKeySequence::Refresh,this),&QShortcut::activated,this,[this]{refresh();});
        connect(new QShortcut(Qt::Key_Escape,this),&QShortcut::activated,this,[this]{if (docked) hide();});
        connect(&tray,&QSystemTrayIcon::activated,this,[this](auto reason) {
            if (reason==QSystemTrayIcon::Trigger) isVisible()?hide():open();
        });
        connect(&timer,&QTimer::timeout,this,[this]{refresh();});
        connect(&minute,&QTimer::timeout,this,[this]{if (isVisible()) render();});
        refresh();
        if (docked) {
            qApp->setQuitOnLastWindowClosed(false);
            fillMenu(context,true);
            tray.setContextMenu(&context);
            tray.show();
        }
        timer.start(300000);
        minute.start(60000);
        if (!docked || demo) open();
    }
    bool event(QEvent* e) override {
        if (e->type()==QEvent::WindowDeactivate && docked)
            QTimer::singleShot(0,this,[this]{
                if (!isActiveWindow() && !QApplication::activePopupWidget() && !QApplication::activeModalWidget()) hide();
            });
        return QWidget::event(e);
    }
    bool testMenus() {
        const QRect work(-1920,0,1920,1040);
        if (menuBounds(work,{-800,800,300,32},-700,{250,300})!=QRect(-825,498,250,300) ||
            menuBounds(work,{-300,20,300,32},-35,{250,300})!=QRect(-260,54,250,300)) return false;
        auto check=[&](MenuButton& button,QMenu& menu,int x) {
            QPoint local(x,button.height()/2);
            auto global=button.mapToGlobal(local);
            if (x<0) {
                QKeyEvent key(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
                QApplication::sendEvent(&button,&key);
                global=button.mapToGlobal(QPoint(button.width()/2,button.height()/2));
            } else {
                QMouseEvent press(QEvent::MouseButtonPress,local,global,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
                QMouseEvent release(QEvent::MouseButtonRelease,local,global,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
                QApplication::sendEvent(&button,&press);
                QApplication::sendEvent(&button,&release);
            }
            const QRect row(button.mapToGlobal(QPoint()),button.size());
            const auto expected=menuBounds(button.screen()->availableGeometry(),row,global.x(),menu.sizeHint());
            bool ok=menu.isVisible() && menu.geometry()==expected;
            if (&menu==&switcher) ok=ok && menu.activeAction() && menu.activeAction()->isChecked();
            if (!ok) qWarning()<<"popup alignment"<<button.text()<<row<<global<<expected<<menu.geometry();
            menu.hide();
            return ok;
        };
        if (!check(picker,switcher,12) || !check(picker,switcher,picker.width()-12) ||
            !check(picker,switcher,-1) || !check(addButton,providers,10) ||
            !check(addButton,providers,addButton.width()-10) || !check(addButton,providers,-1) ||
            !check(settingsButton,options,10) || !check(settingsButton,options,-1)) return false;
        QMenu many(this);
        for (int i=0;i<100;++i) many.addAction(QString::number(i));
        auto last=many.actions().last();
        picker.openMenu(many,last);
        bool visible=many.rect().contains(many.actionGeometry(last).center()) &&
                     many.geometry()==picker.placement(many.sizeHint());
        if (!visible) qWarning()<<"long menu"<<many.geometry()<<many.actionGeometry(last)<<picker.placement(many.sizeHint());
        many.hide();
        return visible;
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
        if (accounts.size()!=2 || selected!=0 || !isVisible() || !scroll.widget() || tray.icon().isNull() || grab().isNull()) return false;
        if (!testMenus()) return false;
        auto body=scroll.widget();
        auto card=body->findChild<QFrame*>("quota");
        if (!card || card->property("highlighted").toBool() ||
            !body->findChild<QLabel*>("subscriptionDate") ||
            body->findChildren<QLabel*>("costFigure").size()!=6 ||
            !body->findChild<QWidget*>("dailyCost")) return false;
        if (scroll.widget()->findChildren<QProgressBar*>().size()!=1) return false;
        auto meter=body->findChild<QProgressBar*>();
        if (!meter || meter->value()!=560 || meter->toolTip().isEmpty()) return false;
        QEnterEvent enter({1,1},{1,1},{1,1});
        QApplication::sendEvent(card,&enter);
        if (card->property("highlighted").toBool()) return false;
        QuotaCard optIn(true);
        if (optIn.property("highlighted").toBool()) return false;
        QApplication::sendEvent(&optIn,&enter);
        if (!optIn.property("highlighted").toBool()) return false;
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(&optIn,&leave);
        if (optIn.property("highlighted").toBool()) return false;
        picker.click();
        switcher.setActiveAction(switcher.actions().last());
        QKeyEvent confirm(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
        QApplication::sendEvent(&switcher,&confirm);
        if (selected!=1 || switcher.isVisible() || scroll.widget()->findChildren<QProgressBar*>().size()!=4) return false;
        hideClaude=true;
        refresh();
        if (scroll.widget()->findChildren<QProgressBar*>().size()!=2) return false;
        used=true;
        selectAccount(-1);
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
