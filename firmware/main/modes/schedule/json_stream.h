#pragma once

#include <stddef.h>
#include <stdint.h>

namespace fd {

// A tiny streaming JSON reader.  It never builds a tree, it just calls
// `onValue` for every scalar with its path, so a multi hundred kilobyte API
// response needs only a few hundred bytes of RAM.
//
//   {"data": [{"name": "Talk", "tags": ["a"]}]}
//   -> onValue("/data/0/name", "Talk")
//      onValue("/data/0/tags/0", "a")
//
// Strings arrive decoded (without quotes), numbers and literals as raw text.
// Keys and values are truncated at kMaxToken bytes, deeper nesting than
// kMaxDepth is skipped silently.
class JsonStream {
public:
    static constexpr size_t kMaxToken = 160;
    static constexpr int kMaxDepth = 8;

    // Return false from the callback to abort the current document
    // (feed() then ignores everything until reset()).
    using ValueHandler = bool (*)(void* ctx, const char* path, const char* value);

    explicit JsonStream(ValueHandler handler, void* ctx) : handler_(handler), ctx_(ctx) {}

    void reset();
    void feed(const char* data, size_t len);

    bool aborted() const { return aborted_; }
    bool failed() const { return failed_; }

private:
    enum class State {
        Value,       // expecting a value
        InString,    // reading a string (key or value)
        InEscape,
        InUnicode,
        InLiteral,   // number, true, false, null
        AfterString, // string read, waiting for ':' (key) or anything else (value)
        AfterValue,  // expecting , or } or ]
        ExpectKey,
    };

    struct Level {
        bool isObject;
        int index;   // array index or -1
        char key[32];
    };

    void onScalar();
    void openLevel(bool isObject);
    void closeLevel();
    void pushChar(char c);
    void buildPath(char* out, size_t len, const char* leaf) const;

    ValueHandler handler_;
    void* ctx_;
    State state_ = State::Value;
    Level stack_[16];   // paths are only tracked up to kMaxDepth
    int depth_ = -1;          // -1 = before the top level value
    char token_[kMaxToken];
    size_t tokenLen_ = 0;
    uint16_t unicode_ = 0;
    int unicodeLeft_ = 0;
    bool aborted_ = false;
    bool failed_ = false;
};

}  // namespace fd
