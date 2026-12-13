#include "compat.hpp"
#include <chrono>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace serendipity {
namespace StringUtil {
std::string lastSequence(const std::string& s, std::size_t n) {
    if (n > s.size()) throw std::out_of_range("lastSequence length exceeds string length");
    return s.substr(s.size()-n);
}
std::string afterSequence(const std::string& s, const std::string& key, std::size_t n) {
    // Match Java exactly: indexOf(sequence) + sequence.length(), followed by
    // the idx == 0 empty-string special case and substring bounds checking.
    const auto found = s.find(key);
    const std::ptrdiff_t idx = (found == std::string::npos ? -1 : static_cast<std::ptrdiff_t>(found))
                             + static_cast<std::ptrdiff_t>(key.size());
    if (idx == 0) return {};
    if (idx < 0 || static_cast<std::size_t>(idx) > s.size() || n > s.size() - static_cast<std::size_t>(idx))
        throw std::out_of_range("afterSequence range exceeds string length");
    return s.substr(static_cast<std::size_t>(idx), n);
}
std::string afterSequence(const std::string& s, const std::string& key) {
    // Java String.indexOf(sequence) + sequence.length(); idx == 0 returns empty.
    const auto found = s.find(key);
    const std::ptrdiff_t idx = (found == std::string::npos ? -1 : static_cast<std::ptrdiff_t>(found))
                             + static_cast<std::ptrdiff_t>(key.size());
    if (idx == 0) return {};
    if (idx < 0 || static_cast<std::size_t>(idx) > s.size())
        throw std::out_of_range("afterSequence index exceeds string length");
    return s.substr(static_cast<std::size_t>(idx));
}
std::string beforeSequence(const std::string& s, const std::string& key) {
    auto p=s.find(key); return p==std::string::npos ? s : s.substr(0,p);
}
std::string normalize(const std::string& s) {
    std::string out; out.reserve(s.size());
    for(std::size_t i=0;i<s.size();++i) if(!(s[i]==' ' && i+1<s.size() && s[i+1]==' ')) out.push_back(s[i]);
    return out;
}
std::string replaceAll(std::string s,const std::string& from,const std::string& to) {
    if(from.empty()) return s;
    std::size_t p=0; while((p=s.find(from,p))!=std::string::npos) { s.replace(p,from.size(),to); p+=to.size(); }
    return s;
}
void translate(std::string& s,const std::vector<char>& table) {
    for(char& c:s) { auto u=static_cast<unsigned char>(c); if(u<table.size()) c=table[u]; }
}
void translate(std::string& s,const std::map<char,char>& table) {
    for(char& c:s) { auto i=table.find(c); if(i!=table.end()) c=i->second; }
}
int countOccurrences(const std::string& s,char c) { int n=0; for(char x:s) if(x==c) ++n; return n; }
}

XorShiftRandom::XorShiftRandom(std::uint64_t seed):seed_(seed){}
XorShiftRandom::XorShiftRandom():seed_(static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count())){}
std::uint64_t XorShiftRandom::nextLong() {
    seed_ ^= seed_ >> 12; seed_ ^= seed_ << 25; seed_ ^= seed_ >> 27;
    return seed_ * 0x2545F4914F6CDD1DULL;
}
std::uint64_t XorShiftRandom::nextSparseLong() { return nextLong() & nextLong() & nextLong(); }

namespace {
struct Average { std::int64_t total=0; std::uint64_t count=0; };
struct Frequency { std::uint64_t count=0, hit=0; };
std::mutex debugMutex;
std::map<std::string,Average> averages;
std::map<std::string,Frequency> counters;
}
void Debugger::dbg_mean_of(const std::string& n,std::int64_t v) { std::lock_guard<std::mutex> l(debugMutex); auto& a=averages[n]; ++a.count; a.total+=v; }
void Debugger::dbg_hit_on(const std::string& n,bool h) { std::lock_guard<std::mutex> l(debugMutex); auto& a=counters[n]; ++a.count; if(h) ++a.hit; }
void Debugger::print() {
    std::lock_guard<std::mutex> l(debugMutex);
    for(const auto& [n,a]:averages) if(a.count) std::printf("Average of <%s>\t | Mean: %lld Hits: %llu\n",n.c_str(),static_cast<long long>(a.total/static_cast<std::int64_t>(a.count)),static_cast<unsigned long long>(a.count));
    for(const auto& [n,a]:counters) if(a.count) std::printf("Hits of <%s>\t | Hits: %llu Frequency: %.02f%%\n",n.c_str(),static_cast<unsigned long long>(a.count),100.0*static_cast<double>(a.hit)/static_cast<double>(a.count));
}
void Debugger::clear() { std::lock_guard<std::mutex> l(debugMutex); averages.clear(); counters.clear(); }
}
