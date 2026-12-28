#define NOMINMAX
#include <winsock2.h>
#include <iphlpapi.h>
#include "kimi_desktop.h"

namespace qb::kimi_desktop {
namespace {
struct Socket {
    SOCKET fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    ~Socket() { if (fd!=INVALID_SOCKET) closesocket(fd); }
    bool write(std::string_view data) const {
        while (!data.empty()) {
            int n=send(fd,data.data(),int(data.size()),0);
            if (n<=0) return false;
            data.remove_prefix(n);
        }
        return true;
    }
};

// Verify the server side of this exact connection before sending the local
// session header. A stale instance file or a reused listening port is not proof.
bool desktopPeer(SOCKET fd,const sockaddr_in& server,DWORD pid) {
    sockaddr_in client{};
    int len=sizeof client;
    if (getsockname(fd,reinterpret_cast<sockaddr*>(&client),&len)) return false;
    DWORD bytes=0;
    std::vector<BYTE> table;
    for (int attempt=0;attempt<3;++attempt) {
        auto r=GetExtendedTcpTable(table.data(),&bytes,FALSE,AF_INET,TCP_TABLE_OWNER_PID_CONNECTIONS,0);
        if (r==ERROR_INSUFFICIENT_BUFFER) {
            table.resize(bytes);
            continue;
        }
        if (r!=NO_ERROR || table.empty()) return false;
        auto rows=reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(table.data());
        for (DWORD i=0;i<rows->dwNumEntries;++i) {
            auto& row=rows->table[i];
            if (row.dwOwningPid==pid && row.dwState==MIB_TCP_STATE_ESTAB &&
                row.dwLocalAddr==server.sin_addr.s_addr && row.dwLocalPort==server.sin_port &&
                row.dwRemoteAddr==client.sin_addr.s_addr && row.dwRemotePort==client.sin_port)
                return true;
        }
        break;
    }
    return false;
}

std::string usage(const Str& dir,Instance target) {
    Handle process;
    process.h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,target.pid);
    wchar_t image[4096];
    DWORD count=DWORD(std::size(image));
    if (!process.h || !QueryFullProcessImageNameW(process.h,0,image,&count) ||
        _wcsicmp(image,executable().c_str())) return {};

    Socket s;
    sockaddr_in server{};
    server.sin_family=AF_INET;
    server.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    server.sin_port=htons(target.port);
    DWORD timeout=10000;
    if (s.fd==INVALID_SOCKET ||
        setsockopt(s.fd,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<char*>(&timeout),sizeof timeout) ||
        setsockopt(s.fd,SOL_SOCKET,SO_SNDTIMEO,reinterpret_cast<char*>(&timeout),sizeof timeout) ||
        connect(s.fd,reinterpret_cast<sockaddr*>(&server),sizeof server) ||
        !desktopPeer(s.fd,server,target.pid) || WaitForSingleObject(process.h,0)!=WAIT_TIMEOUT) return {};

    // A single bounded loopback request. Never proxy, redirect, or pass the
    // local server token to the public API. Desktop owns the OAuth refresh.
    {
        Secret local;
        auto n=readFile(dir+L"\\server.token",local);
        if (!n || n>4096) return {};
        std::string_view token(local.file.data(),n);
        while (token.ends_with('\r') || token.ends_with('\n')) token.remove_suffix(1);
        if (!headerSafe(token)) return {};
        auto head="GET /api/v1/oauth/usage HTTP/1.1\r\nHost: 127.0.0.1:"+std::to_string(target.port)+
            "\r\nConnection: close\r\nAccept: application/json\r\nAuthorization: Bearer ";
        if (!s.write(head) || !s.write(token) || !s.write("\r\n\r\n")) return {};
    }
    std::string response;
    const auto deadline=GetTickCount64()+timeout;
    while (response.size()<65536 && GetTickCount64()<deadline) {
        char buf[4096];
        auto n=recv(s.fd,buf,sizeof buf,0);
        if (n<0) return {};
        if (!n) {
            auto split=response.find("\r\n\r\n");
            if (split==response.npos || !response.starts_with("HTTP/1.1 200 ")) return {};
            return response.substr(split+4);
        }
        response.append(buf,n);
    }
    return {};
}
}

std::string hostUsage(const Str& dir) {
    const auto folder=dir+L"\\server\\instances\\";
    WIN32_FIND_DATAW info{};
    auto search=FindFirstFileW((folder+L"*.json").c_str(),&info);
    if (search==INVALID_HANDLE_VALUE) return {};
    struct Search { HANDLE h; ~Search(){FindClose(h);} } cleanup{search};
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2,2),&data)) return {};
    struct Startup { ~Startup(){WSACleanup();} } startup;
    do {
        Secret f;
        auto n=readFile(folder+info.cFileName,f);
        if (!n) continue;
        auto target=instance({f.file.data(),n});
        if (!target.pid) continue;
        auto body=usage(dir,target);
        if (!body.empty()) return body;
    } while (FindNextFileW(search,&info));
    return {};
}
}
