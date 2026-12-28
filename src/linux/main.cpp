#include "data.h"
#include "provider_tabs.h"
#include "usage_ui.h"
#include "account_form.h"
#include <QtGui/QDesktopServices>
#include <QtWidgets/QMessageBox>
#include "demo_cost.h"
#include <QtCore/QSettings>
#include <QtCore/QThreadPool>
#include <QtGui/QActionGroup>
#include <QtGui/QContextMenuEvent>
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
    QByteArray identity,sessionKey;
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
    bool localCosts=true,hover=false,clockTime=false,systemTheme=false;
    int workdays=0;
    QNetworkAccessManager api;
    QSettings settings;
    QSystemTrayIcon tray;
    FlyMenu context,options{this},providers{this},switcher{this};
    QWidget homePage;
    MenuButton picker,addButton{"添加账号"},settingsButton{"设置"};
    int selected=-1,tab=3,activeSlot=3,editSlot=-1;
    qb::ProviderTabs<QString> pins{{"codex","antigravity",QString{}}};
    ProviderTab tabs[4];
    QHash<QString,std::weak_ptr<Account>> lastPicked;
    QScrollArea formPage;
    AccountForm editor;
    bool editing=false;
    QPushButton heading,refreshBtn,dashboard{"用量仪表盘"},statusPage{"服务状态"};
    QLabel plan;
    QScrollArea scroll;
    QString hint;
    QTimer timer,minute;
    QPoint anchor;
    std::vector<std::shared_ptr<Account>> accounts;
    QThreadPool pool;

    void save() {
        if (demo) return;
        settings.setValue("dark",dark);
        settings.setValue("systemTheme",systemTheme);
        settings.setValue("clockTime",clockTime);
        settings.setValue("used",used);
        settings.setValue("hideClaude",hideClaude);
        settings.setValue("localCosts",localCosts);
        settings.setValue("highlightOnHover",hover);
        settings.setValue("workdays",workdays);
        settings.remove("accounts");
        settings.beginWriteArray("accounts");
        int stored=0;
        for (int i=0;i<int(accounts.size());++i) {
            if (accounts[i]->source.path=="session") continue;
            settings.setArrayIndex(stored++);
            settings.setValue("alias",accounts[i]->source.alias);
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
    void add(Source src,QByteArray key={},int slot=-1) {
        append(src);
        for (int i=0;i<int(accounts.size());++i)
            if (accounts[i]->source==src) {
                accounts[i]->sessionKey=std::move(key);
                selectAccount(i,slot<0?pins.destination(src.key,-1):slot);
                query(accounts[i]);
                break;
            }
        save();
    }
    void load() {
        if (demo) {
            append({"codex",{}});
            append({"antigravity",{}});
            selected=tab=activeSlot=0;
            dark=true;
            return;
        }
        systemTheme=settings.value("systemTheme",true).toBool();
        dark=systemTheme?systemDark():settings.value("dark").toBool();
        clockTime=settings.value("clockTime",false).toBool();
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
            Source src{settings.value("service").toString(),settings.value("file").toString(),settings.value("alias").toString()};
            if (src.path!="session") append(src);
            if (accounts.size()>prior && accounts.back()->source.key=="codex") {
                accounts.back()->identity=settings.value("identity").toByteArray();
                accounts.back()->history.decode(view(settings.value("pace").toByteArray()));
            }
        }
        settings.endArray();
        if (first) append({"codex",{}});
        auto saved=settings.value("providerTabs").toStringList();
        if (saved.size()==3 && pins.restore({saved[0],saved[1],saved[2]})) {
            for (int i=0;i<3;++i) {
                auto& key=pins.keys[i];
                if (key!="codex" && key!="antigravity" && preferred(i)<0) key.clear();
            }
        }
        fillVacancies();
        for (int i=0;i<3;++i) if (preferred(i)>=0) {
            activeSlot=i;
            selected=preferred(i);
            tab=group(accounts[selected]->source);
            break;
        }
    }
    void savePins() {
        if (demo) return;
        settings.setValue("providerTabs",QStringList{pins.keys[0],pins.keys[1],pins.keys[2]});
        settings.sync();
    }
    void fillVacancies() {
        for (auto& a:accounts) {
            int empty=pins.find({});
            if (empty<0) break;
            if (pins.find(a->source.key)<0) pins.assign(empty,a->source.key);
        }
    }
    int group(const Source& src) const {
        return src.key=="codex"?0:src.key=="antigravity"?1:2;
    }
    int preferred(const QString& key) const {
        int first=-1;
        for (int i=0;i<int(accounts.size());++i) if (accounts[i]->source.key==key) {
            if (accounts[i]==lastPicked.value(key).lock()) return i;
            if (first<0) first=i;
        }
        return first;
    }
    int preferred(int slot) const { return preferred(pins.keys[slot]); }
    static bool systemDark() {
        return qApp->palette().window().color().lightness()<128;
    }
    void theme() {
        if (systemTheme) dark=systemDark();
        auto css=panelStyle(dark);
        setStyleSheet(css);
        context.setStyleSheet(css);
        auto ink=dark?Qt::white:Qt::black;
        addButton.setIcon(symbol("add",ink,16));
        dashboard.setIcon(symbol("chart",ink,16));
        statusPage.setIcon(symbol("status",ink,16));
        if (editing) editor.refreshMark(dark);
        update();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        paintGlass(p,rect(),dark);
    }
    void selectAccount(int index,int slot=-1) {
        if (index>=int(accounts.size())) return;
        selected=index;
        tab=index<0?3:group(accounts[index]->source);
        if (index<0) activeSlot=3;
        else {
            const auto& key=accounts[index]->source.key;
            if (slot<0) slot=pins.find(key);
            if (pins.assign(slot,key)) savePins();
            activeSlot=slot<0?3:slot;
            lastPicked[key]=accounts[index];
        }
        render();
        scroll.verticalScrollBar()->setValue(0);
    }
    void selectTab(int slot) {
        if (slot==3) return selectAccount(-1);
        if (slot==activeSlot) return;
        if (pins.keys[slot].isEmpty()) return switchProvider(slot);
        int index=preferred(slot);
        if (index<0) {
            activeSlot=slot;
            selected=-1;
            tab=pins.keys[slot]=="codex"?0:1;
            render();
        } else selectAccount(index,slot);
    }
    void editService(const qb::ServiceSpec& spec,int slot=-1) {
        editSlot=slot;
        if (!isVisible()) open();
        int n=0;
        for (auto& a:accounts) if (a->source.key==spec.id) ++n;
        editor.begin(spec,dark,demo,n?QString("账号 %1").arg(n+1):QString("默认"));
        editing=true;
        homePage.hide();
        formPage.show();
        formPage.verticalScrollBar()->setValue(0);
        fit();
    }
    void finishEditor() {
        editor.clearKey();
        editing=false;
        formPage.hide();
        homePage.show();
        render();
        fit();
    }
    void eraseAccount(std::shared_ptr<Account> account) {
        auto it=std::find(accounts.begin(),accounts.end(),account);
        if (it==accounts.end()) return;
        const auto& key=account->source.key;
        int slot=pins.find(key);
        int index=int(it-accounts.begin());
        accounts.erase(it);
        account->sessionKey.clear();
        if (index<selected) --selected;
        else if (index==selected) selected=-1;
        if (slot>=0 && preferred(slot)<0) {
            lastPicked.remove(key);
            pins.keys[slot].clear();
            fillVacancies();
            savePins();
        }
        save();
        if (activeSlot==3 && selected<0 && tab!=3) return selectAccount(-1);
        if (activeSlot!=3 && selected<0 && activeSlot==slot) {
            if (preferred(slot)>=0) return selectAccount(preferred(slot),slot);
            for (int i=0;i<3;++i) if (preferred(i)>=0) return selectAccount(preferred(i),i);
            return selectAccount(-1);
        }
        render();
    }
    void confirmRemoval(const std::shared_ptr<Account>& account) {
        if (demo) return;
        if (QMessageBox::question(this,"移除账号","从 QuotaBar 移除 "+account->source.title()+"？",
                QMessageBox::Yes|QMessageBox::No,QMessageBox::No)==QMessageBox::Yes)
            eraseAccount(account);
    }
    void switchProvider(int slot) {
        switcher.rebuild();
        QAction* current=nullptr;
        for (int i=0;i<int(accounts.size());++i) {
            const auto& src=accounts[i]->source;
            if (preferred(src.key)!=i) continue;
            auto label=src.title().section(" · ",0,0).replace("&","&&");
            int other=pins.find(src.key);
            if (other>=0 && other!=slot) label+=QString("\t与标签 %1 交换").arg(other+1);
            auto action=switcher.addAction(label,this,[this,i,slot]{selectAccount(i,slot);});
            action->setCheckable(true);
            action->setChecked(other==slot);
            if (action->isChecked()) current=action;
        }
        if (!accounts.empty()) switcher.addSeparator();
        fillAdd(*switcher.branch("添加平台…"),true,slot);
        tabs[slot].openMenu(switcher,current);
    }
    void switchAccount() {
        switcher.rebuild();
        QAction* current=nullptr;
        for (int i=tab==3?-1:0;i<int(accounts.size());++i) {
            if (tab!=3 && (selected<0 || accounts[i]->source.key!=accounts[selected]->source.key)) continue;
            QString name=i<0?QString("账号总览"):accounts[i]->source.title();
            auto label=picker.fontMetrics().elidedText(name,Qt::ElideMiddle,280);
            auto action=switcher.addAction(label.replace("&","&&"),this,[this,i]{selectAccount(i);});
            action->setCheckable(true);
            action->setChecked(i==selected);
            if (action->isChecked()) current=action;
        }
        if (!demo && selected>=0) {
            switcher.addSeparator();
            switcher.addAction("移除当前账号…",this,[this,a=accounts[selected]]{confirmRemoval(a);});
        }
        picker.openMenu(switcher,current);
    }
    void fillCatalog(FlyMenu& menu,int slot=-1) {
        menu.addAction("连接 CodexBar 报告…\tJSON",this,[this,slot]{
            auto path=QFileDialog::getOpenFileName(this,"选择 CodexBar JSON 报告",{},"JSON (*.json)");
            if (!path.isEmpty()) add({"report",path},{},slot);
        })->setEnabled(!demo);
        menu.addSeparator();
        for (const auto& service:qb::services) {
            auto name=QString::fromUtf8(service.name)+(QString::fromUtf8(service.id)=="claude"?"\t本机 / API":"\tAPI");
            menu.addAction(name,this,[this,spec=&service,slot]{editService(*spec,slot);});
        }
    }
    void fillAdd(FlyMenu& menu,bool all=false,int slot=-1) {
        if (all || tab==3 || tab==0) {
            menu.addAction("Codex · 默认登录",this,[this,slot]{add({"codex",{}},{},slot);})->setEnabled(!demo);
            menu.addAction("Codex · 登录目录…",this,[this,slot]{
                auto path=QFileDialog::getExistingDirectory(this,"选择包含 auth.json 的 Codex 目录");
                if (!path.isEmpty()) add({"codex",path},{},slot);
            })->setEnabled(!demo);
        }
        if (all || tab==3 || tab==1)
            menu.addAction("Antigravity · 当前 agy 登录",this,[this,slot]{add({"antigravity",{}},{},slot);})->setEnabled(!demo);
        if (all || tab==3) {
            menu.addSeparator();
            fillCatalog(*menu.branch("更多平台"),slot);
        } else if (tab==2) fillCatalog(menu);
    }
    void fillMenu(FlyMenu& menu,bool fromTray) {
        menu.rebuild();
        if (fromTray) {
            menu.addAction("显示额度",this,[this]{open();});
            menu.addAction("立即刷新\tF5",this,[this]{refresh();});
            menu.addSeparator();
        }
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
        check("显示已用额度",used,[this]{render();});
        check("显示具体重置时间",clockTime,[this]{render();});
        auto appearance=menu.branch("外观");
        const char* modes[]={"跟随系统","浅色","深色"};
        for (int i=0;i<3;++i) {
            auto mode=appearance->addAction(modes[i],this,[this,i]{
                systemTheme=i==0;
                dark=i==2;
                theme();
                save();
                render();
            });
            mode->setCheckable(true);
            mode->setChecked(i==(systemTheme?0:dark?2:1));
        }
        menu.addSeparator();
        check("悬停时高亮额度卡片",hover,[this]{render();});
        check("统计本地费用和 Token\tCodex",localCosts,[this]{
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
        auto pacing=menu.branch("每周工作天数");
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
        menu.addSeparator();
        check("隐藏 Claude 额度\tAntigravity",hideClaude,[this]{
            for (auto& a:accounts) if (!a->groups.empty())
                a->rows=single(a->source,usageData(a->groups,hideClaude));
            render();
        });
        menu.addSeparator();
        if (fromTray) fillAdd(*menu.branch("添加账号"),true);
        else fillCatalog(*menu.branch("更多平台"));
        if (!demo) {
            auto remove=menu.branch("移除账号");
            remove->setEnabled(!accounts.empty());
            for (int i=0;i<int(accounts.size());++i) {
                auto label=accounts[i]->source.title().replace("&","&&");
                remove->addAction(label,this,[this,a=accounts[i]]{confirmRemoval(a);});
            }
        }
        if (fromTray) {
            menu.addSeparator();
            menu.addAction("退出 QuotaBar",qApp,&QCoreApplication::quit);
        }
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
            if (std::find(accounts.begin(),accounts.end(),a)==accounts.end()) return;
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
        } else fetchHttp(api,src,a->sessionKey,complete,[a](QByteArray identity){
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
        v->setContentsMargins(0,0,0,0);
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
        auto caption=tab==0?QString("Codex"):tab==1?QString("Antigravity"):tab==3?QString("账号总览"):QString("更多平台");
        auto name=caption;
        auto spec=selected<0?nullptr:accounts[selected]->source.spec();
        if (selected>=0) {
            const auto& src=accounts[selected]->source;
            if (spec) caption=QString::fromUtf8(spec->name);
            name=src.title().section(" · ",1);
            if (name.isEmpty()) name=src.key=="antigravity"?"当前登录":"默认";
        } else if (tab==3) name=QString("%1 个账号").arg(accounts.size());
        heading.setText(heading.fontMetrics().elidedText(caption,Qt::ElideRight,153));
        picker.setVisible(selected>=0 || tab==3);
        picker.setText(picker.fontMetrics().elidedText(name,Qt::ElideMiddle,106).replace("&","&&")+"  ▾");
        picker.setToolTip(name);
        plan.setText(tab==3?(used?"已用额度":"剩余额度"):"");
        addButton.setText(tab==0?"添加 Codex 账号…":tab==1?"添加 Antigravity 账号…":tab==2?"添加平台…":"添加账号…");
        dashboard.setVisible(tab==0 || (spec && *spec->dashboard));
        statusPage.setVisible(tab<2);
        for (int i=0;i<4;++i) {
            int index=i==3?-1:preferred(i);
            QString key=i==3?"overview":pins.keys[i];
            if (key.isEmpty()) key="more";
            QString text=key=="codex"?"Codex":key=="antigravity"?"Antigravity":i==3?"总览":"更多平台";
            double value=-1;
            if (index>=0) {
                const auto& a=*accounts[index];
                text=a.source.title().section(" · ",0,0);
                if (!a.rows.empty()) for (const auto& m:a.rows.front().data.metrics)
                    if (m.remaining>=0) {
                        value=m.blocked?0:m.remaining;
                        break;
                    }
            }
            tabs[i].display(key,text,i==activeSlot,dark,used && value>=0?100-value:value);
        }
        auto now=QDateTime::currentSecsSinceEpoch();
        if (accounts.empty() || (selected<0 && tab!=3)) label("请点击下方「添加账号」开始监控。");
        for (int i=0;i<int(accounts.size());++i) {
            if (tab!=3 && i!=selected) continue;
            auto& a=*accounts[i];
            if (a.busy) ++busy;
            if (a.last>last) last=a.last;
            if (tab==3) {
                if (i) {
                    auto rule=new QFrame;
                    rule->setObjectName("rule");
                    rule->setFixedHeight(1);
                    v->addWidget(rule);
                }
                const auto title=a.source.title();
                auto text=title;
                if (a.source.key=="codex") text=a.source.path.isEmpty()?"默认":QDir(a.source.path).dirName();
                if (a.source.key=="antigravity") text="当前登录";
                auto openAccount=new QPushButton;
                openAccount->setObjectName("overviewAccount");
                openAccount->setToolTip(title);
                openAccount->setAccessibleName(title);
                openAccount->setIcon(symbol(a.source.key,dark?Qt::white:Qt::black,16));
                openAccount->setText(heading.fontMetrics().elidedText(text,Qt::ElideMiddle,226).replace("&","&&"));
                openAccount->setCursor(Qt::PointingHandCursor);
                connect(openAccount,&QPushButton::clicked,openAccount,[this,i]{selectAccount(i);},Qt::QueuedConnection);
                v->addWidget(openAccount);
            }
            if (a.rows.empty()) label("正在刷新…");
            for (auto& row:a.rows) {
                auto& data=row.data;
                auto title=QString::fromStdString(row.name);
                if (!row.account.empty()) title+=" · "+QString::fromStdString(row.account);
                if (a.source.key=="report") {
                    if (!data.plan.empty()) title+="   "+QString::fromStdString(data.plan);
                    v->addSpacing(6);
                    label(title,"title");
                } else if (tab!=3) plan.setText(QString::fromStdString(data.plan));
                if (a.source.key=="report" && data.captured>0)
                    label("快照 · "+QDateTime::fromSecsSinceEpoch(data.captured).toString("MM/dd HH:mm"),"note");
                if (!data.error.empty()) label(QString::fromStdString(data.error),"note");
                auto card=tab==3?nullptr:new QuotaCard(hover);
                OverviewLines summary;
                bool any=false;
                for (auto& m:data.metrics) {
                    auto line=QString::fromStdString(m.label);
                    if (hideClaude && row.id=="antigravity" && a.source.key=="report" &&
                        line.contains("claude",Qt::CaseInsensitive)) continue;
                    any=true;
                    bool valid=m.remaining>=0 && m.remaining<=100;
                    if (valid && (lowest<0 || m.remaining<lowest)) lowest=m.remaining;
                    if (card) card->addMetric(m,used,workdays,a.source.key=="codex"?&a.history:nullptr,now,clockTime);
                    else summary.add(m,used);
                }
                if (!any && !data.metrics.empty()) label("Claude 额度已隐藏","note");
                if (!card) {
                    for (const auto& line:summary.lines) label(line,"summary");
                    continue;
                }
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
        hint=status+(used?"  ·  已用额度":"  ·  剩余额度");
        refreshBtn.setText(demo?"刚刚更新  ·  离线演示":status+"  ·  点击刷新");
        double value=used && lowest>=0?100-lowest:lowest;
        tray.setToolTip("QuotaBar · "+hint+(value<0?QString{}:" "+pct(value)));
        tray.setIcon(meterIcon(value));
        if (isVisible() && (docked || demo)) fit();
    }
    void fit() {
        layout()->activate();
        homePage.layout()->activate();
        auto content=scroll.widget()->layout();
        int desired=content->totalHeightForWidth(scroll.width());
        if (desired<0) desired=content->totalSizeHint().height();
        int panelHeight=editing?editor.sizeHint().height()+4:
            std::clamp(height()-scroll.height()+desired+2,180,710);
        auto display=docked?QGuiApplication::screenAt(anchor):screen();
        auto work=(display?display:QGuiApplication::primaryScreen())->availableGeometry();
        resize(std::min(310,work.width()),std::min(panelHeight,work.height()));
        if (docked) {
            int x=std::clamp(anchor.x()-width()/2,work.left(),std::max(work.left(),work.right()+1-width()));
            int y=anchor.y()<=work.top()?work.top():work.bottom()+1-height();
            if (anchor.x()<work.left() || anchor.x()>work.right())
                y=std::clamp(anchor.y()-height()/2,work.top(),std::max(work.top(),work.bottom()+1-height()));
            move(x,y);
        }
    }
    void open() {
        if (systemTheme && dark!=systemDark()) theme();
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
        resize(310,580);
        if (docked) setAttribute(Qt::WA_TranslucentBackground);
        auto pages=new QVBoxLayout(this);
        pages->setContentsMargins(0,0,0,0);
        pages->setSizeConstraint(QLayout::SetNoConstraint);
        pages->addWidget(&homePage);
        pages->addWidget(&formPage);
        formPage.setWidgetResizable(true);
        formPage.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        formPage.setWidget(&editor);
        formPage.hide();
        editor.back=[this]{finishEditor();};
        editor.relayout=[this]{if (editing) QTimer::singleShot(0,this,[this]{fit();});};
        editor.save=[this](Source src,QByteArray key){
            if (demo) return;
            for (auto& a:accounts) if (a->source.key==src.key) {
                if (a->source==src && src.path!="session") {
                    finishEditor();
                    add(a->source,{},editSlot);
                    return;
                }
                if (a->source.alias.compare(src.alias,Qt::CaseInsensitive)==0)
                    return editor.warn("此平台已有同名账号，请更换名称");
            }
            finishEditor();
            add(src,std::move(key),editSlot);
        };
        auto layout=new QVBoxLayout(&homePage);
        layout->setContentsMargins(6,4,6,5);
        layout->setSpacing(0);
        auto rule=[&] {
            auto line=new QFrame;
            line->setObjectName("rule");
            line->setFixedHeight(1);
            auto inset=new QHBoxLayout;
            inset->setContentsMargins(10,6,10,6);
            inset->addWidget(line);
            layout->addLayout(inset);
        };
        auto tiles=new QHBoxLayout;
        tiles->setSpacing(1);
        for (int i=0;i<4;++i) {
            tiles->addWidget(&tabs[i],1);
            connect(&tabs[i],&QPushButton::clicked,this,[this,i]{selectTab(i);});
            if (i<3) {
                tabs[i].setContextMenuPolicy(Qt::CustomContextMenu);
                connect(&tabs[i],&QWidget::customContextMenuRequested,this,[this,i]{switchProvider(i);});
            }
        }
        layout->addLayout(tiles);
        rule();
        auto header=new QGridLayout;
        header->setHorizontalSpacing(4);
        header->setVerticalSpacing(0);
        header->setContentsMargins(10,0,10,0);
        heading.setObjectName("heading");
        heading.setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        picker.setObjectName("picker");
        picker.setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        picker.setAccessibleName("切换账号");
        refreshBtn.setObjectName("stamp");
        refreshBtn.setAccessibleName("刷新额度");
        refreshBtn.setToolTip("点击刷新 · F5");
        plan.setProperty("role","note");
        plan.setTextFormat(Qt::PlainText);
        header->addWidget(&heading,0,0);
        header->addWidget(&picker,0,1);
        header->addWidget(&refreshBtn,1,0);
        header->addWidget(&plan,1,1,Qt::AlignRight);
        header->setColumnStretch(0,6);
        header->setColumnStretch(1,5);
        layout->addLayout(header);
        rule();
        scroll.setWidgetResizable(true);
        scroll.setFrameShape(QFrame::NoFrame);
        scroll.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        layout->addWidget(&scroll,1);
        rule();
        auto action=[&](QPushButton* button) {
            button->setFixedHeight(24);
            button->setCursor(Qt::PointingHandCursor);
            layout->addWidget(button);
        };
        action(&addButton);
        action(&dashboard);
        action(&statusPage);
        rule();
        settingsButton.setText("设置…");
        action(&settingsButton);
        auto about=new QPushButton("关于 QuotaBar");
        action(about);
        auto quit=new QPushButton("退出");
        action(quit);
        connect(quit,&QPushButton::clicked,qApp,&QCoreApplication::quit);
        connect(about,&QPushButton::clicked,this,[this]{
            QMessageBox::about(this,"QuotaBar","QuotaBar 0.5.12  ·  Linux\n\n每 5 分钟刷新额度。\n部分服务图标来自 CodexBar。");
        });
        connect(&heading,&QPushButton::clicked,this,[this]{refresh();});
        connect(&dashboard,&QPushButton::clicked,this,[this]{
            auto spec=selected<0?nullptr:accounts[selected]->source.spec();
            if (!demo) QDesktopServices::openUrl(QUrl(spec?spec->dashboard:"https://chatgpt.com/settings/usage?tab=overview"));
        });
        connect(&statusPage,&QPushButton::clicked,this,[this]{
            if (!demo) QDesktopServices::openUrl(QUrl(tab==0?"https://status.openai.com/":"https://www.google.com/appsstatus/dashboard/"));
        });
        load();
        theme();
        connect(&picker,&QPushButton::clicked,this,[this]{switchAccount();});
        connect(&addButton,&QPushButton::clicked,this,[this]{
            providers.rebuild();
            fillAdd(providers);
            addButton.openMenu(providers);
        });
        connect(&settingsButton,&QPushButton::clicked,this,[this]{
            fillMenu(options,false);
            settingsButton.openMenu(options);
        });
        connect(&context,&QMenu::aboutToShow,this,[this]{fillMenu(context,true);});
        connect(&refreshBtn,&QPushButton::clicked,this,[this]{refresh();});
        connect(new QShortcut(QKeySequence::Refresh,this),&QShortcut::activated,this,[this]{refresh();});
        connect(new QShortcut(Qt::Key_Escape,this),&QShortcut::activated,this,[this]{if (editing) finishEditor();else if (docked) hide();});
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
        if ((e->type()==QEvent::ApplicationPaletteChange || e->type()==QEvent::ThemeChange) && systemTheme && dark!=systemDark()) {
            theme();
            render();
        }
        if (e->type()==QEvent::Hide && editing) editor.clearKey();
        if (e->type()==QEvent::WindowDeactivate && docked)
            QTimer::singleShot(0,this,[this]{
                if (!isActiveWindow() && !QApplication::activePopupWidget() && !QApplication::activeModalWidget()) hide();
            });
        return QWidget::event(e);
    }
    bool testCascade() {
        auto work=screen()->availableGeometry();
        if (work.width()<520 || work.height()<420) return true;
        for (int side:{1,-1}) {
            FlyMenu parent(this);
            auto above=parent.addAction("上一项");
            auto submenu=parent.branch("更多平台");
            for (int i=0;i<8;i++) submenu->addAction(QString("测试平台 %1").arg(i));
            int x=side>0?work.left()+20:work.right()-parent.sizeHint().width()-20;
            parent.popup({x,work.bottom()-parent.sizeHint().height()-25});
            auto opener=submenu->menuAction();
            auto row=parent.actionGeometry(opener).translated(parent.pos());
            auto move=[&](QPoint point) {
                QMouseEvent e(QEvent::MouseMove,parent.mapFromGlobal(point),point,Qt::NoButton,Qt::NoButton,Qt::NoModifier);
                QApplication::sendEvent(&parent,&e);
            };
            auto start=row.center();
            move(start);
            parent.setActiveAction(opener);
            if (!submenu->isVisible()) submenu->popup(row.topRight());
            const auto box=submenu->geometry();
            const auto last=submenu->actionGeometry(submenu->actions().last()).translated(box.topLeft());
            if ((side==1?box.left()!=parent.geometry().right()+1:box.right()+1!=parent.x()) ||
                std::abs(last.bottom()-row.bottom())>1) {
                qWarning()<<"nested placement"<<parent.geometry()<<row<<box<<last;
                return false;
            }
            auto to=parent.actionGeometry(above).translated(parent.pos()).center();
            to.rx()+=side*parent.width()/4;
            move(to);
            if (!submenu->isVisible() || parent.activeAction()!=opener) return false;
            move({start.x(),to.y()});
            if (submenu->isVisible() || parent.activeAction()!=above) return false;
            parent.hide();
        }
        return true;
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
        if (!testMenus() || !testCascade()) return false;
        auto openKodo=Source{"openkodo",{}}.spec();
        if (!openKodo || !QFile::exists(":/icons/openkodo.svg")) return false;
        editService(*openKodo);
        if (!editing || !formPage.isVisible()) return false;
        finishEditor();
        for (auto action:options.actions()) if (action->text()=="显示具体重置时间") {
            action->trigger();
            bool found=false;
            for (auto label:scroll.widget()->findChildren<QLabel*>())
                if (label->text().endsWith(" 重置") && label->toolTip().endsWith("后重置")) found=true;
            action->trigger();
            if (!found || clockTime) return false;
        }
        auto spec=Source{"kimi",{}}.spec();
        if (!spec || !QFile::exists(":/icons/kimi.svg")) return false;
        editService(*spec);
        auto fields=editor.findChildren<QLineEdit*>();
        if (!editing || !formPage.isVisible() || homePage.isVisible() || fields.size()!=2) return false;
        auto key=fields.last();
        if (key->isVisible() || key->echoMode()!=QLineEdit::Password) return false;
        for (auto option:editor.findChildren<QPushButton*>()) if (option->text()=="密钥") option->click();
        if (!key->isVisible() || key->isEnabled()) return false;
        finishEditor();
        if (editing || !homePage.isVisible() || selected!=0) return false;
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
        if (switcher.actions().size()!=1 || !switcher.actions().first()->isChecked()) return false;
        switcher.hide();
        tabs[0].click();
        if (switcher.isVisible() || selected!=0) return false;
        tabs[1].click();
        if (switcher.isVisible() || selected!=1) return false;
        picker.click();
        QKeyEvent confirm(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
        QApplication::sendEvent(&switcher,&confirm);
        if (selected!=1 || switcher.isVisible() || scroll.widget()->findChildren<QProgressBar*>().size()!=4) return false;
        hideClaude=true;
        refresh();
        if (scroll.widget()->findChildren<QProgressBar*>().size()!=2) return false;
        used=true;
        selectAccount(-1);
        auto overview=scroll.widget();
        auto links=overview->findChildren<QPushButton*>("overviewAccount");
        if (links.size()!=2 || links.first()->icon().isNull() || overview->findChild<QProgressBar*>() ||
            overview->findChild<QWidget*>("dailyCost")) return false;
        bool weekly=false,combined=false;
        for (auto line:overview->findChildren<QLabel*>()) {
            weekly|=line->text().contains("7d  44%");
            combined|=line->text().contains("Gemini") && line->text().contains("5h  32%") && line->text().contains("7d  16%");
        }
        links.first()->click();
        qApp->processEvents();
        if (!weekly || !combined || selected!=0 || !scroll.widget()->findChild<QWidget*>("dailyCost")) return false;
        append({"openkodo","session","test"});
        append({"kimi","session","test"});
        selectAccount(2,0);
        selectAccount(3,1);
        selectAccount(0,2);
        if (preferred(0)!=2 || preferred(1)!=3 || preferred(2)!=0) return false;
        tabs[2].click();
        if (switcher.isVisible() || selected!=0) return false;
        auto pos=tabs[2].rect().center();
        QContextMenuEvent contextClick(QContextMenuEvent::Mouse,pos,tabs[2].mapToGlobal(pos));
        QApplication::sendEvent(&tabs[2],&contextClick);
        if (!switcher.isVisible() || switcher.actions().size()<3) return false;
        switcher.setActiveAction(switcher.actions().at(2));
        QKeyEvent swap(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
        QApplication::sendEvent(&switcher,&swap);
        if (activeSlot!=2 || selected!=2 || preferred(0)!=0) return false;
        eraseAccount(accounts[2]);
        if (selected!=1 || preferred(2)!=1 || preferred(1)!=2) return false;
        auto original=qApp->palette();
        fillMenu(options,false);
        QMenu* appearance=nullptr;
        for (auto action:options.actions()) if (action->text()=="外观") appearance=action->menu();
        if (!appearance || appearance->actions().size()!=3) return false;
        appearance->actions()[2]->trigger();
        if (!dark || systemTheme) return false;
        appearance->actions()[1]->trigger();
        if (dark || systemTheme) return false;
        appearance->actions()[0]->trigger();
        if (!systemTheme) return false;
        for (bool night:{true,false}) {
            auto palette=original;
            palette.setColor(QPalette::Window,night?Qt::black:Qt::white);
            qApp->setPalette(palette);
            qApp->processEvents();
            if (dark!=night) return false;
        }
        qApp->setPalette(original);
        return true;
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
