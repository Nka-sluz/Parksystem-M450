#pragma once
// Kopieren von Texten in feste Puffer: kürzt bei Platzmangel, das Ergebnis ist
// immer mit '\0' abgeschlossen. nullptr wird wie "" behandelt.

#include <stddef.h>
#include <string.h>

namespace park {

inline void copyString(char* dst, size_t dstLen, const char* src) {
    if (dstLen == 0) return;
    strncpy(dst, src != nullptr ? src : "", dstLen - 1);
    dst[dstLen - 1] = '\0';
}

// Variante für Arrays: die Puffergrösse ergibt sich aus dem Typ.
template <size_t N>
inline void copyString(char (&dst)[N], const char* src) {
    copyString(dst, N, src);
}

}  // namespace park
