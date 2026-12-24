#include "json_stream.h"

#include <stdio.h>
#include <string.h>

namespace fd {

namespace {

inline bool isSpace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

inline int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

}  // namespace

void JsonStream::reset() {
    state_ = State::Value;
    depth_ = -1;
    tokenLen_ = 0;
    unicodeLeft_ = 0;
    aborted_ = false;
    failed_ = false;
}

void JsonStream::pushChar(char c) {
    if (tokenLen_ + 1 < kMaxToken) token_[tokenLen_++] = c;
}

void JsonStream::buildPath(char* out, size_t len, const char* leaf) const {
    size_t o = 0;
    for (int i = 0; i < depth_ && i < kMaxDepth; i++) {
        if (stack_[i].isObject) {
            o += (size_t) snprintf(out + o, len - o, "/%s", stack_[i].key);
        } else {
            o += (size_t) snprintf(out + o, len - o, "/%d", stack_[i].index);
        }
    }
    snprintf(out + o, len - o, "/%s", leaf);
}

void JsonStream::onScalar() {
    token_[tokenLen_] = 0;

    if (depth_ >= kMaxDepth) return;   // inside something we do not care about

    char path[kMaxDepth * 34 + kMaxToken];
    char leaf[12];
    if (depth_ >= 0) {
        Level& level = stack_[depth_];
        if (level.isObject) {
            buildPath(path, sizeof(path), level.key);
        } else {
            snprintf(leaf, sizeof(leaf), "%d", level.index);
            buildPath(path, sizeof(path), leaf);
        }
    } else {
        path[0] = 0;
    }

    if (!handler_(ctx_, path, token_)) aborted_ = true;

    if (depth_ >= 0 && !stack_[depth_].isObject) stack_[depth_].index++;
}

void JsonStream::openLevel(bool isObject) {
    depth_++;
    if (depth_ >= 16) { failed_ = true; return; }
    if (depth_ >= kMaxDepth) return;
    stack_[depth_].isObject = isObject;
    stack_[depth_].index = 0;
    stack_[depth_].key[0] = 0;
}

void JsonStream::closeLevel() {
    if (depth_ < 0 || depth_ >= 16) { failed_ = true; return; }
    depth_--;
    // the container itself was a value of its parent
    if (depth_ >= 0 && depth_ < kMaxDepth && !stack_[depth_].isObject) stack_[depth_].index++;
}

void JsonStream::feed(const char* data, size_t len) {
    if (aborted_) return;

    for (size_t i = 0; i < len && !failed_ && !aborted_; i++) {
        char c = data[i];

        switch (state_) {
            case State::Value:
                if (isSpace(c)) break;
                if (c == '{') { openLevel(true); state_ = State::ExpectKey; break; }
                if (c == '[') { openLevel(false); break; }
                if (c == ']') { closeLevel(); state_ = State::AfterValue; break; }   // empty array
                if (c == '"') { tokenLen_ = 0; state_ = State::InString; break; }
                tokenLen_ = 0;
                pushChar(c);
                state_ = State::InLiteral;
                break;

            case State::ExpectKey:
                if (isSpace(c)) break;
                if (c == '}') { closeLevel(); state_ = State::AfterValue; break; }
                if (c == '"') { tokenLen_ = 0; state_ = State::InString; break; }
                failed_ = true;
                break;

            case State::InString:
                if (c == '"') { state_ = State::AfterString; break; }
                if (c == '\\') { state_ = State::InEscape; break; }
                if ((uint8_t) c >= 0x20) pushChar(c);
                break;

            case State::InEscape:
                switch (c) {
                    case 'n': pushChar('\n'); state_ = State::InString; break;
                    case 't': pushChar('\t'); state_ = State::InString; break;
                    case 'r': pushChar('\r'); state_ = State::InString; break;
                    case 'b': state_ = State::InString; break;
                    case 'f': state_ = State::InString; break;
                    case 'u': unicode_ = 0; unicodeLeft_ = 4; state_ = State::InUnicode; break;
                    default: pushChar(c); state_ = State::InString; break;
                }
                break;

            case State::InUnicode: {
                int v = hexValue(c);
                if (v < 0) { failed_ = true; break; }
                unicode_ = (uint16_t) ((unicode_ << 4) | v);
                if (--unicodeLeft_ > 0) break;
                uint32_t cp = unicode_;
                if (cp < 0x80) {
                    pushChar((char) cp);
                } else if (cp < 0x800) {
                    pushChar((char) (0xC0 | (cp >> 6)));
                    pushChar((char) (0x80 | (cp & 0x3F)));
                } else {
                    pushChar((char) (0xE0 | (cp >> 12)));
                    pushChar((char) (0x80 | ((cp >> 6) & 0x3F)));
                    pushChar((char) (0x80 | (cp & 0x3F)));
                }
                state_ = State::InString;
                break;
            }

            case State::InLiteral:
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                    c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E') {
                    pushChar(c);
                    break;
                }
                onScalar();
                state_ = State::AfterValue;
                i--;    // handle the delimiter in the next iteration
                break;

            case State::AfterString:
                if (isSpace(c)) break;
                if (c == ':' && depth_ >= 0 && depth_ < kMaxDepth && stack_[depth_].isObject) {
                    token_[tokenLen_] = 0;
                    strncpy(stack_[depth_].key, token_, sizeof(stack_[depth_].key) - 1);
                    stack_[depth_].key[sizeof(stack_[depth_].key) - 1] = 0;
                    state_ = State::Value;
                    break;
                }
                onScalar();
                state_ = State::AfterValue;
                i--;
                break;

            case State::AfterValue:
                if (isSpace(c)) break;
                if (c == ',') {
                    if (depth_ < 0) { failed_ = true; break; }
                    state_ = stack_[depth_].isObject ? State::ExpectKey : State::Value;
                    break;
                }
                if (c == '}' || c == ']') {
                    closeLevel();
                    break;
                }
                failed_ = true;
                break;
        }
    }
}

}  // namespace fd
