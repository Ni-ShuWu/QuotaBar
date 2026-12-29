// Panel actions shared by the overview, account switcher and tray menus.
// Stable local IDs keep labels and tray preferences separate from credentials.
    Account* byId(uint64_t id) const {
        if (id) for (auto& a:accounts) if (a->id==id) return a.get();
        return nullptr;
    }
    void identify(Account& a) {
        auto& p=a.profile;
        auto key=providerKey(p)+L"|"+(p.viewer()?std::to_wstring(a.viewerId):
            p.extra()?(p.imported?imports.path:Str{})+L"|"+p.alias:p.home);
        a.id=qb::cost::fingerprint({reinterpret_cast<const char*>(key.data()),key.size()*sizeof(wchar_t)});
        wchar_t label[37]{};
        DWORD size=sizeof label;
        if (!demo && !RegGetValueW(HKEY_CURRENT_USER,qb::reg,(L"Label-"+std::to_wstring(a.id)).c_str(),
                RRF_RT_REG_SZ,nullptr,label,&size)) a.nickname=label;
    }
    Str displayName(const Account* a) const {
        if (!privacy) return a->nickname.empty()?a->profile.name():a->nickname;
        int n=0;
        for (auto& item:accounts) {
            if (providerKey(item->profile)==providerKey(a->profile)) ++n;
            if (item.get()==a) break;
        }
        return L"账号 "+std::to_wstring(n);
    }
    Str displayTitle(const Account* a) const { return a->profile.platform()+L" · "+displayName(a); }
    void pinTray(uint64_t id) {
        if (!demo && RegSetKeyValueW(HKEY_CURRENT_USER,qb::reg,L"TrayAccount",REG_QWORD,&id,sizeof id))
            return warn(L"未能保存托盘偏好");
        trayAccount=id;
        updateTray();
    }
    void renameAccount(Account* a) {
        renameId=a->id;
        form->rename(a->profile.platform(),privacy?Str{}:displayName(a),logoId(providerKey(a->profile)));
        openEditor();
        SetFocusTo(form->name);
    }
    void saveName() {
        auto a=byId(renameId);
        if (!a) return closeEditor();
        auto label=form->name->text;
        if (label.size()>36 || label.find_first_of(L"|\r\n\t")!=Str::npos ||
                (!label.empty() && label.find_first_not_of(L' ')==Str::npos))
            return form->message(L"请输入有效名称");
        for (auto& b:accounts) if (b.get()!=a && providerKey(b->profile)==providerKey(a->profile) &&
            !_wcsicmp((label.empty()?a->profile.name():label).c_str(),displayName(b.get()).c_str()))
            return form->message(L"此平台已有同名账号");
        if (!demo && RegSetKeyValueW(HKEY_CURRENT_USER,qb::reg,(L"Label-"+std::to_wstring(a->id)).c_str(),
            REG_SZ,label.c_str(),DWORD((label.size()+1)*sizeof(wchar_t)))) return form->message(L"未能保存名称");
        a->nickname=label;
        closeEditor();
        updateTray();
    }
    void inspect(Account* a) {
        if (!a) return;
        selected[a->profile.tab()]=a;
        if (a->profile.extra()) preferredAlias[providerKey(a->profile)]=a->profile.name();
        select(a->profile.tab(),true);
    }
    void rowAction(Account* a,MenuSource src) {
        if (!src.context) PostMessageW(hwnd,openAccountMessage,WPARAM(a->id),0);
        else {
            menuAccount=a->id;
            menu(Mode::Account,src);
        }
    }
    uint64_t menuAccount=0;
    void rowMenu(Menu& m) {
        auto a=byId(menuAccount);
        if (!a) return;
        m.Item(L"查看详情",{},L"",[this,a]{inspect(a);});
        m.Item(a->profile.viewer()?L"刷新账号池":a->profile.imported?L"重新读取报告":L"刷新此账号",
            glyph::kRefresh,L"",[this,a]{refresh(true,a);});
        m.Sub(L"固定到标签",[this,a](Menu& child){
            for (int i=0;i<3;++i)
                child.Item(L"标签 "+std::to_wstring(i+1),{},tabs[order[i]]->GetLabel(),
                           [this,i,a]{showAccount(a,i);});
        });
        m.Check(L"固定到托盘图标",trayAccount==a->id,[this,a](bool on){pinTray(on?a->id:0);});
        m.Item(L"重命名…",{},L"",[this,a]{renameAccount(a);},!privacy);
        if (demo) return;
        m.Separator();
        if (a->profile.imported) m.Item(L"断开报告连接",{},L"",[this]{command(31);});
        else if (a->profile.viewer()) m.Item(L"由 Context Viewer 管理",{},L"",nullptr,false);
        else for (int i=0;i<int(accounts.size());++i) if (accounts[i].get()==a)
            m.Item(L"移除账号…",{},L"",[this,i]{command(5,i+1);});
    }
    void swapTabs(int from,int to) {
        if (from<0 || to<0 || from>=3 || to>=3 || from==to) return;
        std::swap(pins.keys[from],pins.keys[to]);
        if (activeSlot==from) activeSlot=to;
        else if (activeSlot==to) activeSlot=from;
        savePins();
        updateTray();
    }
    void cycleTabs(int step) {
        if (menuOpen || editor->visible) return;
        int slot=activeSlot;
        do {
            slot=(slot+step+4)%4;
            if (slot==3 || pinned(slot)) return activateTab(slot);
        } while (slot!=activeSlot);
    }
    Str keyName() const {
        if (!shortcut) return L"关闭";
        Str s;
        if (shortcut&MOD_CONTROL) s+=L"Ctrl+";
        if (shortcut&MOD_ALT) s+=L"Alt+";
        if (shortcut&MOD_SHIFT) s+=L"Shift+";
        if (shortcut&MOD_WIN) s+=L"Win+";
        auto key=HIWORD(shortcut);
        if (key>=VK_F1) s+=L"F"+std::to_wstring(key-VK_F1+1);
        else s+=wchar_t(key);
        return s;
    }
    bool bindKey(DWORD combination) {
        if (combination==shortcut) return true;
        int nextId=3-hotkeyId;
        if (combination && !RegisterHotKey(hwnd,nextId,LOWORD(combination)|MOD_NOREPEAT,HIWORD(combination)))
            return false;
        if (shortcut) UnregisterHotKey(hwnd,hotkeyId);
        shortcut=combination;
        hotkeyId=nextId;
        return true;
    }
    bool captureKey(UINT message,WPARAM vk) {
        if (!capturing || (message!=WM_KEYDOWN && message!=WM_SYSKEYDOWN)) return false;
        DWORD mods=0;
        if (GetKeyState(VK_CONTROL)<0) mods|=MOD_CONTROL;
        if (GetKeyState(VK_MENU)<0) mods|=MOD_ALT;
        if (GetKeyState(VK_SHIFT)<0) mods|=MOD_SHIFT;
        if (GetKeyState(VK_LWIN)<0 || GetKeyState(VK_RWIN)<0) mods|=MOD_WIN;
        bool clear=vk==VK_BACK || vk==VK_DELETE;
        if (vk!=VK_ESCAPE && !clear && (!(mods&(MOD_CONTROL|MOD_ALT|MOD_WIN)) ||
            !((vk>='0' && vk<='9') || (vk>='A' && vk<='Z') || (vk>=VK_F1 && vk<=VK_F12)))) return true;
        capturing=false;
        if (vk!=VK_ESCAPE) {
            if (!bindKey(clear?0:MAKELONG(mods,vk))) warn(L"该快捷键已被占用，请改用其他组合。");
            else if (!demo && RegSetKeyValueW(HKEY_CURRENT_USER,qb::reg,L"Shortcut",REG_DWORD,&shortcut,sizeof shortcut))
                warn(L"无法保存快捷键，本次设置仅对当前运行有效。");
        }
        updateTray();
        return true;
    }
    void tokensAction(Menu& m) {
        if (demo) return;
        if (tokens.busy()) {
            m.Item(L"正在上报 Token 用量…",{},L"",nullptr,false);
            return;
        }
        auto path=qb::tokens::find();
        if (path.empty()) return;
        m.Item(L"上报 Token 用量",{},L"",[this,path]{
            tokens.start(path);
            tokensMessage=L"正在上报 Token 用量…";
            updateTray();
        });
    }
    bool pollTokens(ULONGLONG now) {
        if (auto result=tokens.poll()) {
            tokensMessage=*result?L"Token 用量已上报":L"上报失败，请检查 tokens-cli 登录状态和网络。";
            clearTokensAt=now+15000;
            if (tray && (!IsWindowVisible(hwnd) || closing)) {
                auto notice=icon;
                notice.uFlags=NIF_INFO;
                notice.dwInfoFlags=*result?NIIF_INFO:NIIF_WARNING;
                wcscpy_s(notice.szInfoTitle,L"QuotaBar");
                wcsncpy_s(notice.szInfo,tokensMessage.c_str(),_TRUNCATE);
                Shell_NotifyIconW(NIM_MODIFY,&notice);
            }
            return true;
        }
        if (tokens.busy() || tokensMessage.empty() || now<clearTokensAt) return false;
        tokensMessage.clear();
        return true;
    }
    void moreMenu(Menu& m) {
        if (service<2) m.Item(L"服务状态",{},L"",[this]{
            openLink(service==0?L"https://status.openai.com/":
                L"https://www.google.com/appsstatus/dashboard/products/npdyhgECDJ6tB66MxXyo/history");
        });
        m.Item(L"全部刷新",glyph::kRefresh,L"F5",[this]{command(2);});
        tokensAction(m);
        m.Item(L"关于 QuotaBar",{},L"",[this]{menu(Mode::About);});
        m.Separator();
        m.Item(L"退出 QuotaBar",glyph::kPower,L"",[this]{quit();});
    }
    void refreshState() {
        bool busy=false,ok=true;
        for (auto& a:accounts) if (service==2 || a.get()==current()) {
            busy|=a->busy() || (a->profile.viewer() && viewer.worker.joinable()) ||
                (a->profile.imported && imports.worker.joinable());
            ok&=a->failure.empty() && !a->fallback;
        }
        if (service==2) busy|=viewer.worker.joinable() || imports.worker.joinable();
        if (busy!=heading->busy)
            heading->setRefresh(busy,ok && (service!=2 || !accounts.empty()) && reportError.empty());
    }
