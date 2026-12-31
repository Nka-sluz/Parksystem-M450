// Kasse-Simulator: führt die unveränderte Firmware der Kasse
// (src/kasse/main.cpp, setup() und loop()) auf dem PC aus.
//
//   kasse-sim.exe [port]          Standard-Port 8080, nur 127.0.0.1
//
// Zusätzlich zur Firmware gibt es zwei Endpunkte NUR im Simulator, damit die
// Black-Box-Tests Parkdauern ohne Warten prüfen können:
//   POST /sim/advance?ms=<n>   Uhr der Kasse (millis()) um n ms vorstellen
//   GET  /sim/time             aktuelle millis()
// Antwort jeweils text/plain "now=<ms>\n".

#include <ctype.h>
#include <stdlib.h>

#include <chrono>
#include <cstdint>
#include <string>

#include "Arduino.h"
#include "WebServer.h"
#include "WiFi.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using SockLen = int;
static void closeSocket(std::intptr_t s) { closesocket(static_cast<SOCKET>(s)); }
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using SockLen = socklen_t;
static void closeSocket(std::intptr_t s) { close(static_cast<int>(s)); }
#endif

// Firmware der Kasse (src/kasse/main.cpp)
void setup();
void loop();

SimSerial Serial;
SimWiFi WiFi;

namespace {

const auto startTime = std::chrono::steady_clock::now();
uint32_t simOffsetMs = 0;
std::intptr_t listenSock = -1;
int listenPort = 8080;

// Wie HTTPServer::urlDecode (arduino-pico): '+' → ' ', "%XY" → Byte; ungültige
// Hex-Ziffern ergeben wie dort das Byte, das strtol liefert (oft 0).
std::string urlDecode(const std::string& text) {
    std::string decoded;
    char temp[] = "0x00";
    const size_t len = text.size();
    size_t i = 0;
    while (i < len) {
        char c = text[i++];
        if (c == '%' && i + 1 < len) {
            temp[2] = text[i++];
            temp[3] = text[i++];
            c = static_cast<char>(strtol(temp, nullptr, 16));
        } else if (c == '+') {
            c = ' ';
        }
        decoded += c;
    }
    return decoded;
}

// Wie HTTPServer::_parseArguments: "a=1&b=2"; Teile ohne '=' werden übersprungen.
void parseArguments(const std::string& data, std::vector<std::pair<std::string, std::string>>& args) {
    args.clear();
    if (data.empty()) return;
    size_t pos = 0;
    while (true) {
        const size_t eq = data.find('=', pos);
        const size_t amp = data.find('&', pos);
        if (eq == std::string::npos || (amp != std::string::npos && eq > amp)) {
            if (amp == std::string::npos) break;
            pos = amp + 1;
            continue;
        }
        const std::string key = data.substr(pos, eq - pos);
        const std::string value = data.substr(eq + 1, amp == std::string::npos ? std::string::npos : amp - eq - 1);
        args.emplace_back(urlDecode(key), urlDecode(value));
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
}

bool startsWithNoCase(const std::string& s, const char* prefix) {
    const size_t n = strlen(prefix);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; ++i) {
        if (tolower(static_cast<unsigned char>(s[i])) != tolower(static_cast<unsigned char>(prefix[i]))) return false;
    }
    return true;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b;
    return s.substr(a, b - a);
}

const char* reasonPhrase(int code) {
    switch (code) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 500: return "Internal Server Error";
        default: return "";
    }
}

void sendAll(std::intptr_t sock, const char* data, size_t len) {
    while (len > 0 && sock >= 0) {
        const int n = ::send(static_cast<decltype(socket(0, 0, 0))>(sock), data, static_cast<int>(len), 0);
        if (n <= 0) return;
        data += n;
        len -= static_cast<size_t>(n);
    }
}

// Liest bis Ende der Header bzw. bis `want` Bytes im Puffer sind.
bool recvMore(std::intptr_t sock, std::string& buf) {
    char tmp[2048];
    const int n = recv(static_cast<decltype(socket(0, 0, 0))>(sock), tmp, sizeof(tmp), 0);
    if (n <= 0) return false;
    buf.append(tmp, static_cast<size_t>(n));
    return true;
}

}  // namespace

uint32_t millis() {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startTime);
    return static_cast<uint32_t>(elapsed.count()) + simOffsetMs;
}

// ----------------------------------------------------------------------------
//  WebServer
// ----------------------------------------------------------------------------

void SimClient::stop(int) { server_.finish(); }

WebServer::WebServer(int) {}

void WebServer::begin() {
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    const auto s = socket(AF_INET, SOCK_STREAM, 0);
    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(listenPort));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(s, 16) != 0) {
        fprintf(stderr, "[Sim] Port %d nicht verfügbar\n", listenPort);
        exit(1);
    }
    listenSock = static_cast<std::intptr_t>(s);
    printf("[Sim] Kasse-Simulator bereit: http://127.0.0.1:%d/\n", listenPort);
    fflush(stdout);
}

void WebServer::handleClient() {
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(static_cast<decltype(socket(0, 0, 0))>(listenSock), &fds);
    timeval tv{0, 20 * 1000};
    if (select(static_cast<int>(listenSock + 1), &fds, nullptr, nullptr, &tv) <= 0) return;

    const auto c = accept(static_cast<decltype(socket(0, 0, 0))>(listenSock), nullptr, nullptr);
    sock_ = static_cast<std::intptr_t>(c);
#ifdef _WIN32
    DWORD timeout = 2000;
#else
    timeval timeout{2, 0};
#endif
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));

    args_.clear();
    headers_.clear();
    contentLength_ = CONTENT_LENGTH_NOT_SET;
    started_ = false;
    chunked_ = false;

    // Request-Zeile und Header
    std::string buf;
    size_t headerEnd;
    while ((headerEnd = buf.find("\r\n\r\n")) == std::string::npos) {
        if (buf.size() > 16384 || !recvMore(sock_, buf)) {
            finish();
            return;
        }
    }
    const std::string head = buf.substr(0, headerEnd);
    std::string rest = buf.substr(headerEnd + 4);

    const size_t lineEnd = head.find("\r\n");
    const std::string requestLine = head.substr(0, lineEnd);
    const size_t sp1 = requestLine.find(' ');
    const size_t sp2 = requestLine.find(' ', sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos) {  // ungültige Anfrage
        finish();
        return;
    }
    const std::string methodStr = requestLine.substr(0, sp1);
    std::string url = requestLine.substr(sp1 + 1, sp2 - sp1 - 1);
    httpMinor_ = requestLine.compare(sp2 + 1, 8, "HTTP/1.0") == 0 ? 0 : 1;

    static const std::pair<const char*, HTTPMethod> methods[] = {
        {"GET", HTTP_GET},     {"HEAD", HTTP_HEAD},       {"POST", HTTP_POST}, {"PUT", HTTP_PUT},
        {"PATCH", HTTP_PATCH}, {"DELETE", HTTP_DELETE}, {"OPTIONS", HTTP_OPTIONS}};
    HTTPMethod method = HTTP_ANY;
    for (const auto& m : methods) {
        if (methodStr == m.first) method = m.second;
    }
    if (method == HTTP_ANY) {  // wie arduino-pico: Verbindung ohne Antwort schliessen
        finish();
        return;
    }

    std::string search;
    const size_t q = url.find('?');
    if (q != std::string::npos) {
        search = url.substr(q + 1);
        url = url.substr(0, q);
    }

    // Header auswerten
    bool encoded = false;
    long length = 0;
    size_t pos = lineEnd == std::string::npos ? head.size() : lineEnd + 2;
    while (pos < head.size()) {
        size_t end = head.find("\r\n", pos);
        if (end == std::string::npos) end = head.size();
        const std::string line = head.substr(pos, end - pos);
        const size_t colon = line.find(':');
        if (colon != std::string::npos) {
            const std::string name = line.substr(0, colon);
            const std::string value = trim(line.substr(colon + 1));
            if (startsWithNoCase(name, "Content-Type") && name.size() == 12) {
                encoded = startsWithNoCase(value, "application/x-www-form-urlencoded");
            } else if (startsWithNoCase(name, "Content-Length") && name.size() == 14) {
                length = atol(value.c_str());
            }
        }
        pos = end + 2;
    }

    if (method == HTTP_POST || method == HTTP_PUT || method == HTTP_PATCH || method == HTTP_DELETE) {
        while (static_cast<long>(rest.size()) < length) {
            if (!recvMore(sock_, rest)) {  // Body unvollständig → abbrechen
                finish();
                return;
            }
        }
        body_ = rest.substr(0, static_cast<size_t>(length > 0 ? length : 0));
        if (length > 0) {
            std::string data = search;
            if (encoded) {
                if (!data.empty()) data += '&';
                data += body_;
            }
            parseArguments(data, args_);
            if (!encoded) args_.emplace_back("plain", body_);
        } else {
            parseArguments(search, args_);
        }
    } else {
        parseArguments(search, args_);
    }

    uri_ = url;
    if (!handleSimRequest(methodStr, url, search)) {
        Handler handler = nullptr;
        for (const auto& r : routes_) {
            if (r.uri == url && (r.method == HTTP_ANY || r.method == method)) {
                handler = r.fn;
                break;
            }
        }
        if (handler == nullptr) handler = notFound_;
        if (handler != nullptr) {
            handler();
        } else {
            send(404, "text/html", ("Not found: " + url).c_str());
        }
    }
    finish();
}

bool WebServer::handleSimRequest(const std::string& method, const std::string& path, const std::string& query) {
    if (path.rfind("/sim/", 0) != 0) return false;
    if (path == "/sim/advance" && method == "POST") {
        const size_t p = query.find("ms=");
        if (p != std::string::npos) simOffsetMs += static_cast<uint32_t>(strtoul(query.c_str() + p + 3, nullptr, 10));
    } else if (!(path == "/sim/time" && method == "GET")) {
        return false;
    }
    char body[32];
    snprintf(body, sizeof(body), "now=%lu\n", static_cast<unsigned long>(millis()));
    send(200, "text/plain", body);
    return true;
}

bool WebServer::hasArg(const char* name) const {
    for (const auto& a : args_) {
        if (a.first == name) return true;
    }
    return false;
}

String WebServer::arg(const char* name) const {
    for (const auto& a : args_) {
        if (a.first == name) return String(a.second);
    }
    return String();
}

void WebServer::sendHeader(const String& name, const String& value, bool first) {
    const std::string line = std::string(name.c_str()) + ": " + value.c_str() + "\r\n";
    headers_ = first ? line + headers_ : headers_ + line;
}

void WebServer::send(int code, const char* contentType, const char* body) {
    if (sock_ < 0 || started_) return;
    started_ = true;
    const size_t bodyLen = body != nullptr ? strlen(body) : 0;
    std::string head = "HTTP/1." + std::to_string(httpMinor_) + " " + std::to_string(code) + " " + reasonPhrase(code) + "\r\n";
    head += std::string("Content-Type: ") + contentType + "\r\n";
    head += headers_;
    if (contentLength_ == CONTENT_LENGTH_NOT_SET) {
        head += "Content-Length: " + std::to_string(bodyLen) + "\r\n";
    } else if (contentLength_ != CONTENT_LENGTH_UNKNOWN) {
        head += "Content-Length: " + std::to_string(contentLength_) + "\r\n";
    } else if (httpMinor_ == 1) {
        chunked_ = true;
        head += "Accept-Ranges: none\r\nTransfer-Encoding: chunked\r\n";
    }
    head += "Connection: close\r\n\r\n";
    sendAll(sock_, head.data(), head.size());
    if (bodyLen > 0) sendContent(body, bodyLen);
}

void WebServer::sendContent(const char* data, size_t len) {
    if (sock_ < 0) return;
    if (!chunked_) {
        sendAll(sock_, data, len);
        return;
    }
    char size[16];
    snprintf(size, sizeof(size), "%zx\r\n", len);
    sendAll(sock_, size, strlen(size));
    if (len > 0) sendAll(sock_, data, len);
    sendAll(sock_, "\r\n", 2);
    if (len == 0) chunked_ = false;  // Abschluss-Chunk gesendet
}

void WebServer::finish() {
    if (sock_ < 0) return;
    if (chunked_) sendContent("", 0);
#ifdef _WIN32
    shutdown(static_cast<SOCKET>(sock_), SD_SEND);
#else
    shutdown(static_cast<int>(sock_), SHUT_WR);
#endif
    closeSocket(sock_);
    sock_ = -1;
}

// ----------------------------------------------------------------------------

int main(int argc, char** argv) {
    if (argc > 1) listenPort = atoi(argv[1]);
    setvbuf(stderr, nullptr, _IONBF, 0);
    setup();
    while (true) loop();
}
