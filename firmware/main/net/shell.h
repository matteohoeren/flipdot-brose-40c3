#pragma once

#include <string>

#include "../engine/engine.h"

namespace fd {

// The text command set, shared by telnet, the USB console, UDP and the web
// terminal.  One command per line, the reply is plain text with "\n" line
// endings.
namespace shell {

std::string execute(const std::string& line, const Session& session);
const char* help();

// Turns a UTF-8 / latin1 command line into lower case ASCII (command names
// are matched case insensitively).
std::string lower(const std::string& s);

}  // namespace shell
}  // namespace fd
