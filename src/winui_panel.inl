// Included inside Panel. The packaged host owns both anonymous pipes.
// Only send display values, never profiles, login paths or credentials.
    bool winui=false;
    std::string incoming;
    void sendHost(std::string message) {
        message.push_back('\n');
        DWORD sent=0;
        if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),message.data(),DWORD(message.size()),&sent,nullptr)
            || sent!=message.size()) {
            quitting=true;
            PostMessageW(hwnd,WM_CLOSE,0,0);
        }
    }
    void publish() {
        qb::Mutable doc(yyjson_mut_doc_new(nullptr),yyjson_mut_doc_free);
        auto d=doc.get();
        auto root=yyjson_mut_obj(d);
        yyjson_mut_doc_set_root(d,root);
        auto text=[d](yyjson_mut_val* obj,const char* key,const Str& s) {
            auto n=WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);
            std::string value(n,0);
            if (n) WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),value.data(),n,nullptr,nullptr);
            yyjson_mut_obj_add_strcpy(d,obj,key,value.c_str());
        };
        yyjson_mut_obj_add_bool(d,root,"Used",used);
        yyjson_mut_obj_add_bool(d,root,"Privacy",privacy);
        yyjson_mut_obj_add_bool(d,root,"Tray",tray);
        yyjson_mut_obj_add_uint(d,root,"Theme",systemTheme?0:manualDark?2:1);
        yyjson_mut_obj_add_uint(d,root,"Current",current()?current()->id:0);
        yyjson_mut_obj_add_uint(d,root,"Pinned",trayAccount);
        auto items=yyjson_mut_obj_add_arr(d,root,"Accounts");
        for (auto& item:accounts) {
            auto a=item.get();
            auto row=yyjson_mut_arr_add_obj(d,items);
            yyjson_mut_obj_add_uint(d,row,"Id",a->id);
            text(row,"Provider",a->profile.platform());
            yyjson_mut_obj_add_int(d,row,"Logo",logoId(a->profile.extra()?a->profile.provider:providerKey(a->profile)));
            text(row,"Name",displayName(a));
            text(row,"Plan",a->profile.extra()?qb::utf16(a->data.plan):a->usage()?a->usage()->plan:L"");
            text(row,"Status",a->subtitle());
            yyjson_mut_obj_add_bool(d,row,"Busy",a->busy());
            yyjson_mut_obj_add_bool(d,row,"Failed",!a->failure.empty());
            auto metrics=yyjson_mut_obj_add_arr(d,row,"Metrics");
            auto add=[&](const Str& label,double remaining,int64_t reset,const Str& fallback={}) {
                auto m=yyjson_mut_arr_add_obj(d,metrics);
                text(m,"Label",label);
                text(m,"Reset",resetText(reset,clockTime));
                bool bar=remaining>=0 && remaining<=100;
                yyjson_mut_obj_add_real(d,m,"Remaining",bar?remaining:-1);
                text(m,"Value",bar?percent(used?100-remaining:remaining):fallback);
            };
            if (a->profile.extra()) {
                for (auto& m:a->data.metrics) if (a->visibleMetric(m,hideClaude))
                    add(qb::utf16(m.label),m.remaining,m.reset,
                        privacy && qb::privateAmount(m.text)?L"•••":qb::utf16(m.text));
            } else for (auto& g:a->groups) {
                if (!qb::visibleGroup(g,hideClaude && a->profile.google()) || g.usage.error) continue;
                Str prefix=g.name.empty()?Str{}:qb::utf16(g.name)+L" · ";
                g.usage.eachWindow([&](qb::Period p,qb::WindowData w) {
                    add(prefix+p.label,w.remaining,w.reset);
                });
                for (auto& detail:g.details) {
                    if (detail.amount && privacy) continue;
                    wchar_t amount[64]{};
                    swprintf(amount,64,L"%.10g",detail.value);
                    add(prefix+qb::utf16(detail.label),detail.amount?-1:detail.value,detail.reset,amount);
                }
                if (g.weeklyBlocked) add(L"本周额度已用尽",-1,0,L"已暂停");
            }
        }
        sendHost(qb::serialize(d));
    }

    void readHost() {
        auto input=GetStdHandle(STD_INPUT_HANDLE);
        DWORD available=0;
        if (!PeekNamedPipe(input,nullptr,0,nullptr,&available,nullptr)) return quit();
        if (!available || menuOpen) return;
        char buffer[512];
        DWORD n=0;
        if (!ReadFile(input,buffer,std::min<DWORD>(available,sizeof buffer),&n,nullptr)) return quit();
        incoming.append(buffer,n);
        for (;;) {
            auto end=incoming.find('\n');
            if (end==std::string::npos) break;
            auto line=incoming.substr(0,end);
            incoming.erase(0,end+1);
            if (!line.empty() && line.back()=='\r') line.pop_back();
            if (line=="quit") return quit();
            if (line=="refresh") refresh();
            if (line=="privacy") command(43);
            if (line=="used") command(6);
            if (line=="details") { captureAnchor(false); show(); }
            if (line.starts_with("select ")) {
                if (auto a=byId(std::strtoull(line.c_str()+7,nullptr,10))) {
                    int slot=pins.find(providerKey(a->profile));
                    if (slot>=0) showAccount(a,slot);
                    else inspect(a);
                }
            }
            if (line=="pin" && current()) pinTray(current()->id==trayAccount?0:current()->id);
        }
        if (incoming.size()>128) incoming.clear();
    }
