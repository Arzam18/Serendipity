#pragma once

#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace serendipity {

// C++ counterparts for Java UCIOption, IntegerOption and StringOption.
// The executable's main UCI loop uses the same option rules directly; these
// classes preserve the original option API for native integrations/tools.
class UCIOption {
public:
    explicit UCIOption(std::string name);
    virtual ~UCIOption();
    UCIOption(const UCIOption&) = delete;
    UCIOption& operator=(const UCIOption&) = delete;
    const std::string& name() const { return name_; }
    virtual void set(const std::string& value) = 0;
    virtual std::string getString() const = 0;
    virtual std::string toString() const = 0;
private:
    std::string name_;
};

class UCIOptionRegistry {
public:
    static void addOption(const std::string& name, UCIOption* option);
    static UCIOption* getOption(const std::string& name);
    static void setOption(const std::string& name, const std::string& value);
    static std::vector<std::string> optionDescriptions();
private:
    static void removeOption(const std::string& name, const UCIOption* option);
    static std::map<std::string,UCIOption*>& options();
    static std::mutex& mutex();
    friend class UCIOption;
};

class IntegerOption : public UCIOption {
public:
    IntegerOption(int value, int lowerBound, int upperBound, std::string name);
    void set(const std::string& value) override;
    int get() const { return value_; }
    std::string getString() const override;
    std::string toString() const override;
    int defaultValue() const { return defaultValue_; }
    int lowerBound() const { return lowerBound_; }
    int upperBound() const { return upperBound_; }
private:
    int value_;
    int defaultValue_;
    int lowerBound_;
    int upperBound_;
};

class StringOption : public UCIOption {
public:
    StringOption(std::string value, std::string name);
    void set(const std::string& value) override { value_ = value; }
    const std::string& get() const { return value_; }
    std::string getString() const override { return value_; }
    std::string toString() const override;
private:
    std::string value_;
    std::string defaultValue_;
};

// Java's Tunable is a developer-facing SPSA parameter declaration. It is not
// used by the production search, but its registration and print behavior are
// retained for tuning tools.
class Tunable : public IntegerOption {
public:
    Tunable(int value, int lowerBound, int upperBound, double step, double lr, std::string name);
};

} // namespace serendipity
