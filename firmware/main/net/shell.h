#pragma once

#include <string>

#include "../engine/mode.h"

namespace fd {
// The text command set, shared by telnet, the USB console, UDP and the web
// terminal.  One command per line, the reply is plain text with "\n" line
// endings.  The general commands live in shell.cpp; the rest are the
// commands of the display modes (Mode::textCommands()), which the shell
// hands over to them.
namespace shell {
std::string execute(const std::string& line, const Session& session);
const char* help();
}  // namespace shell
}  // namespace fd
