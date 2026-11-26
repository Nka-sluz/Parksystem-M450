#pragma once
// Gemeinsamer Seitenanfang beider Weboberflächen.

#include "WebOut.h"
#include "WebStyle.h"

// Beginnt die HTML-Antwort und schreibt <head> bis und mit Stylesheet.
// Danach folgen weitere <head>-Inhalte oder direkt "</head>".
inline void htmlHead(WebOut& out, const char* title) {
    out.begin(200, "text/html; charset=utf-8");
    out.raw("<!doctype html><html lang=de><head><meta charset=utf-8>"
            "<meta name=viewport content='width=device-width,initial-scale=1'><title>");
    out.text(title);
    out.raw("</title><style>").raw(WEB_STYLE).raw("</style>");
}
