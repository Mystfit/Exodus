#ifndef EXPAT_CONFIG_H
#define EXPAT_CONFIG_H

// Build settings for expat under Visual Studio. The expat_config.h file supplied in the expat release archive is
// generated for Linux. No entropy source is selected here, since expat always uses rand_s on Windows.
#define BYTEORDER 1234
#define XML_CONTEXT_BYTES 1024
#define XML_DTD 1
#define XML_GE 1
#define XML_NS 1

#endif
