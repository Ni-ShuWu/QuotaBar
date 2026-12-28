#pragma once
#include <array>
#include <utility>

namespace qb {
// The three physical positions are independent of the service-specific views.
// Empty slots open the provider picker. The overview always remains fourth.
template<class Key>
struct ProviderTabs {
    std::array<Key,3> keys;
    static constexpr int overview=3;
    int find(const Key& key) const {
        for (int i=0;i<overview;++i) if (keys[i]==key) return i;
        return -1;
    }
    int destination(const Key& key,int fallback=2) const {
        int slot=find(key);
        if (slot<0) slot=find(Key{});
        return slot>=0?slot:fallback;
    }
    bool assign(int slot,Key key) {
        if (slot<0 || slot>=overview || key==Key{} || keys[slot]==key) return false;
        int other=find(key);
        if (other>=0) std::swap(keys[slot],keys[other]);
        else keys[slot]=std::move(key);
        return true;
    }
    bool restore(const std::array<Key,3>& saved) {
        for (int i=0;i<overview;++i)
            for (int j=0;j<i;++j)
                if (saved[i]!=Key{} && saved[i]==saved[j]) return false;
        keys=saved;
        return true;
    }
};
}
