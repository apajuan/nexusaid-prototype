#pragma once

#define NEXUSAID_VERSION "0.2.11"

#ifndef NEXUSAID_BUILD_DATE
#define NEXUSAID_BUILD_DATE __DATE__ " " __TIME__
#endif

#if defined(NEXUSAID_SIM)
#define NEXUSAID_TARGET "simulator"
#else
#define NEXUSAID_TARGET "hub"
#endif
