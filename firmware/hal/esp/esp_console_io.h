// Serial console lines from UART0 and from the native USB port (whichever
// the PC is plugged into). Read on a small task; taken on the main task.
#pragma once
#include <string>

namespace console_io {
void begin();
bool take_line(std::string& out);
void print(const std::string& s);
}  // namespace console_io
