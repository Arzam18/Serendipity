#include "uci_compat.hpp"

#include <charconv>
#include <iostream>
#include <system_error>

namespace serendipity {

std::map<std::string,UCIOption*>& UCIOptionRegistry::options() {
    static std::map<std::string,UCIOption*> value;
    return value;
}
std::mutex& UCIOptionRegistry::mutex() {
    static std::mutex value;
    return value;
}
void UCIOptionRegistry::addOption(const std::string& name, UCIOption* option) {
    std::lock_guard<std::mutex> lock(mutex());
    options()[name] = option;
}
UCIOption* UCIOptionRegistry::getOption(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex());
    const auto it = options().find(name);
    return it == options().end() ? nullptr : it->second;
}
void UCIOptionRegistry::setOption(const std::string& name, const std::string& value) {
    UCIOption* option = getOption(name);
    if (!option) throw std::out_of_range("Unknown UCI option: " + name);
    option->set(value);
}
std::vector<std::string> UCIOptionRegistry::optionDescriptions() {
    std::lock_guard<std::mutex> lock(mutex());
    std::vector<std::string> result;
    result.reserve(options().size());
    for (const auto& entry : options()) result.push_back(entry.second->toString());
    return result;
}
void UCIOptionRegistry::removeOption(const std::string& name, const UCIOption* option) {
    std::lock_guard<std::mutex> lock(mutex());
    const auto it = options().find(name);
    if (it != options().end() && it->second == option) options().erase(it);
}

UCIOption::UCIOption(std::string name) : name_(std::move(name)) {
    UCIOptionRegistry::addOption(name_, this);
}
UCIOption::~UCIOption() {
    UCIOptionRegistry::removeOption(name_, this);
}

IntegerOption::IntegerOption(int value, int lowerBound, int upperBound, std::string name)
    : UCIOption(std::move(name)), value_(value), defaultValue_(value),
      lowerBound_(lowerBound), upperBound_(upperBound) {
    if (lowerBound > upperBound) throw std::invalid_argument("lowerBound must be <= upperBound");
}
void IntegerOption::set(const std::string& text) {
    int parsed = 0;
    const char* begin = text.data();
    const char* end = begin + text.size();
    // Java Integer.parseInt accepts a leading plus sign; std::from_chars
    // accepts minus but not plus, so normalize that one permitted form.
    if (begin != end && *begin == '+') ++begin;
    if (begin == end) throw std::invalid_argument("Invalid integer UCI option value: " + text);
    const auto result = std::from_chars(begin, end, parsed);
    if (result.ec != std::errc{} || result.ptr != end)
        throw std::invalid_argument("Invalid integer UCI option value: " + text);
    value_ = parsed < lowerBound_ ? lowerBound_ : (parsed > upperBound_ ? upperBound_ : parsed);
}
std::string IntegerOption::getString() const { return std::to_string(value_); }
std::string IntegerOption::toString() const {
    return "option name " + name() + " type spin default " + std::to_string(defaultValue_) +
           " min " + std::to_string(lowerBound_) + " max " + std::to_string(upperBound_);
}

StringOption::StringOption(std::string value, std::string name)
    : UCIOption(std::move(name)), value_(std::move(value)), defaultValue_(value_) {}
std::string StringOption::toString() const {
    return "option name " + name() + " type string default " + defaultValue_;
}

Tunable::Tunable(int value, int lowerBound, int upperBound, double step, double lr, std::string name)
    : IntegerOption(value, lowerBound, upperBound, std::move(name)) {
    std::cout << this->name() << ", int, " << value << ", " << lowerBound << ", "
              << upperBound << ", " << step << ", " << lr << std::endl;
}

} // namespace serendipity
