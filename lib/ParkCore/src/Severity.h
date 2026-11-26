#pragma once
// Schwere einer Meldung für die Weboberfläche. Die Umwandlung in eine
// CSS-Klasse geschieht erst in der Weboberfläche (cssClass() in WebOut.h).

namespace park {

enum class Severity : unsigned char { Ok, Warn, Err };

}  // namespace park
