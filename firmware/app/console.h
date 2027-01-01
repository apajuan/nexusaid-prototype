// Serial console at 115200 baud (R6.4). One command per line.
#pragma once
#include <string>

#include "hub.h"
#include "selftest.h"

class Console {
 public:
  Console(Hub& hub, SelfTest& st, SelfTestHw& hw) : hub_(hub), st_(st), hw_(hw) {}
  // Returns the text to print (may be several lines, ends with '\n').
  std::string handle(const std::string& line);

 private:
  Hub& hub_;
  SelfTest& st_;
  SelfTestHw& hw_;
};
