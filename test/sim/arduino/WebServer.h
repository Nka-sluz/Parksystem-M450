#pragma once
// Kasse-Simulator: Ersatz für <WebServer.h> (arduino-pico) mit echten
// TCP-Sockets. Bildet das Verhalten nach, das man von aussen sieht:
//
//  - eine Verbindung nach der anderen (wie auf dem Pico)
//  - Routing nur bei passendem Pfad UND passender Methode, sonst onNotFound
//    (also 404, kein 405)
//  - Argumente aus der Query und – bei application/x-www-form-urlencoded –
//    aus dem Body; anderer Body (z. B. JSON) landet im Argument "plain"
//  - Argumente ohne '=' werden ignoriert, '+' und %XX werden dekodiert
//  - unbekannte HTTP-Methode → Verbindung ohne Antwort schliessen
//  - Antwort mit Content-Type, Content-Length bzw. chunked, Connection: close
//
// Vorlage: framework-arduinopico/libraries/WebServer/src/Parsing.cpp

#include <stddef.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "Arduino.h"

enum HTTPMethod { HTTP_ANY, HTTP_GET, HTTP_HEAD, HTTP_POST, HTTP_PUT, HTTP_PATCH, HTTP_DELETE, HTTP_OPTIONS };

constexpr size_t CONTENT_LENGTH_UNKNOWN = static_cast<size_t>(-1);
constexpr size_t CONTENT_LENGTH_NOT_SET = static_cast<size_t>(-2);

class WebServer;

// Nur client().stop() wird benutzt: schliesst die Verbindung nach der Antwort.
class SimClient {
public:
    explicit SimClient(WebServer& server) : server_(server) {}
    void stop(int = 0);

private:
    WebServer& server_;
};

class WebServer {
public:
    using Handler = void (*)();

    explicit WebServer(int port);  // Port kommt im Simulator von der Kommandozeile

    void on(const char* uri, HTTPMethod method, Handler fn) { routes_.push_back({uri, method, fn}); }
    void onNotFound(Handler fn) { notFound_ = fn; }
    void begin();
    void handleClient();

    String uri() const { return String(uri_); }
    bool hasArg(const char* name) const;
    String arg(const char* name) const;

    void sendHeader(const String& name, const String& value, bool first = false);
    void setContentLength(size_t len) { contentLength_ = len; }
    void send(int code, const char* contentType, const char* body);
    void sendContent(const char* data, size_t len);
    SimClient& client() { return client_; }

private:
    friend class SimClient;
    struct Route {
        std::string uri;
        HTTPMethod method;
        Handler fn;
    };

    void finish();  // Antwort fertig senden, Verbindung schliessen
    bool handleSimRequest(const std::string& method, const std::string& path, const std::string& query);

    std::vector<Route> routes_;
    Handler notFound_ = nullptr;
    SimClient client_{*this};

    // aktuelle Anfrage
    std::intptr_t sock_ = -1;
    std::string uri_;
    std::vector<std::pair<std::string, std::string>> args_;
    std::string headers_;
    std::string body_;
    size_t contentLength_ = CONTENT_LENGTH_NOT_SET;
    int httpMinor_ = 1;  // HTTP/1.x der Anfrage
    bool started_ = false;
    bool chunked_ = false;
};
