#ifndef UTILS_HPP
#define UTILS_HPP

#include <cstdlib>
#include <sstream>
#include <string>

template <typename T>
string itoa98(T value)
{
    std::ostringstream oss;
    oss << value;
    return oss.str();
}

inline int stoi98(const string &s)
{
    return atoi(s.c_str());
}

inline size_t stoul98(const string &s)
{
    return static_cast<size_t>(strtoul(s.c_str(), NULL, 10));
}

inline size_t hex2size(const string &s)
{
    return static_cast<size_t>(strtoul(s.c_str(), NULL, 16));
}

inline string trim(const string &s)
{
    const string ws    = " \t\r\n";
    size_t       start = s.find_first_not_of(ws);
    if (start == string::npos)
        return "";
    size_t end = s.find_last_not_of(ws);
    return s.substr(start, end - start + 1);
}

inline string toLower(const string &s)
{
    string out = s;
    for (size_t i = 0; i < out.size(); i++)
        if (out[i] >= 'A' && out[i] <= 'Z')
            out[i] += 32;
    return out;
}

inline bool isalldigits(const string& token) {
    if (token.empty()) return false;
    for (size_t i = 0; i < token.size(); ++i) {
        if (!isdigit(token[i])) {return false;}
    }
    return true;
}

inline bool isValidMethod(const string& m) {
    return m == "GET"
        || m == "POST"
        || m == "DELETE";
}

#endif
