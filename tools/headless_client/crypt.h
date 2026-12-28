#pragma once

#include <cstddef>
#include <string>

// DES-CBC login obfuscation used by the EQEmu loginserver (all-zero key and IV).
// Encrypt zero-pads a trailing partial block. Decrypt requires a multiple of 8.
bool HeadlessCryptInit();
void HeadlessCryptShutdown();
bool HeadlessCryptBlock(const char *in, size_t in_len, char *out, bool encrypt);
size_t HeadlessCryptPaddedSize(size_t in_len);
