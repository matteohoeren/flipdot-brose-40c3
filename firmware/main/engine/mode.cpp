#include "mode.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

namespace fd {

static_assert(kModeCount < 255, "mode ids are 8 bit");

namespace modes {

bool valid(ModeId id) {
    return id >= 1 && id <= count();
}

const ModeDef& def(ModeId id) {
    return *kModeTable[valid(id) ? id - 1 : 0];
}

ModeId find(const char* name) {
    if (name == nullptr) return kNoMode;
    for (int i = 0; i < kModeCount; i++) {
        const ModeDef& mode = *kModeTable[i];
        if (!strcasecmp(name, mode.name)) return (ModeId) (i + 1);
        for (const char* alias : mode.aliases) {
            if (!strcasecmp(name, alias)) return (ModeId) (i + 1);
        }
    }
    return kNoMode;
}

const char* name(ModeId id) {
    return valid(id) ? def(id).name : "?";
}

const ModeId* ordered() {
    // filled once, by `order` and then by name
    static ModeId order[kModeCount];
    static bool sorted = false;
    if (!sorted) {
        for (int i = 0; i < kModeCount; i++) order[i] = (ModeId) (i + 1);
        for (int i = 1; i < kModeCount; i++) {
            ModeId id = order[i];
            int j = i - 1;
            while (j >= 0 && (def(order[j]).order > def(id).order ||
                              (def(order[j]).order == def(id).order && strcmp(def(order[j]).name, def(id).name) > 0))) {
                order[j + 1] = order[j];
                j--;
            }
            order[j + 1] = id;
        }
        sorted = true;
    }
    return order;
}

}  // namespace modes

std::vector<std::string> tokenize(const std::string& line) {
    std::vector<std::string> result;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && isspace((unsigned char) line[i])) i++;
        size_t start = i;
        while (i < line.size() && !isspace((unsigned char) line[i])) i++;
        if (i > start) result.push_back(line.substr(start, i - start));
    }
    return result;
}

std::string join(const std::vector<std::string>& args, size_t from) {
    std::string result;
    for (size_t i = from; i < args.size(); i++) {
        if (i > from) result += ' ';
        result += args[i];
    }
    return result;
}

bool parseInt(const std::string& s, int& out) {
    char* end;
    out = (int) strtol(s.c_str(), &end, 10);
    return !s.empty() && *end == 0;
}

std::string lower(const std::string& s) {
    std::string result = s;
    for (char& c : result) c = (char) tolower((unsigned char) c);
    return result;
}

std::string Mode::command(const std::vector<std::string>& args, const Session& from) const {
    (void) args;
    (void) from;
    return "ERR: unknown command, try 'help'\n";
}

}  // namespace fd
