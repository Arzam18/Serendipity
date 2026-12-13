#pragma once
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace serendipity {
namespace StringUtil {
std::string lastSequence(const std::string& value, std::size_t size);
std::string afterSequence(const std::string& value, const std::string& sequence, std::size_t size);
std::string afterSequence(const std::string& value, const std::string& sequence);
std::string beforeSequence(const std::string& value, const std::string& sequence);
std::string normalize(const std::string& value);
std::string replaceAll(std::string value, const std::string& from, const std::string& to);
void translate(std::string& value, const std::vector<char>& table);
void translate(std::string& value, const std::map<char,char>& table);
int countOccurrences(const std::string& value, char character);
}

class XorShiftRandom {
public:
    explicit XorShiftRandom(std::uint64_t seed);
    XorShiftRandom();
    std::uint64_t nextLong();
    std::uint64_t nextSparseLong();
private:
    std::uint64_t seed_;
};

class Debugger {
public:
    static void dbg_mean_of(const std::string& name, std::int64_t value);
    static void dbg_hit_on(const std::string& name, bool hit);
    static void print();
    static void clear();
};
}
