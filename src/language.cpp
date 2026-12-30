// SPDX-License-Identifier: GPL-3.0-or-later
#include "language.hpp"
#include "system.hpp"
#include <infiltratr/i18n.h>

namespace files {
namespace {
View language(View category) {
    auto lang = os::env("LC_ALL");
    if (lang.empty()) lang = os::env(category);
    if (lang.empty()) lang = os::env("LANG");
    return lang;
}
constexpr InfiltratrI18nEntry english[] = {{"Files", "Files"}};
constexpr InfiltratrI18nEntry german[] = {
    {"Apply", "Übernehmen"},
    {"Cancel", "Abbrechen"},
    {"New tab", "Neuer Tab"},
    {"Close preview", "Vorschau schließen"},
    {"Authentication failed. Sign in through the desktop credential service.",
     "Anmeldung fehlgeschlagen. Über den Anmeldedienst des Desktops anmelden."},
    {"Network location disconnected or timed out",
     "Verbindung zum Netzwerkordner getrennt oder Zeitüberschreitung"},
    {"File operation completed", "Dateivorgang abgeschlossen"},
    {"File operation stopped", "Dateivorgang gestoppt"},
    {"Open Files for details.", "Dateien öffnen, um Details anzuzeigen."},
    {"Filter folder", "Ordner filtern"},
    {"Add selection to existing ZIP    /    Enter the archive path",
     "Zu vorhandener ZIP-Datei hinzufügen    /    Archivpfad eingeben"},
    {"Change ownership    /    Numeric UID:GID    /    Enter applies",
     "Besitzer ändern    /    UID:GID    /    Eingabe übernimmt"},
    {"Copy member to other pane or current folder    /    Exact name inside archive",
     "Datei in anderen Bereich oder aktuellen Ordner kopieren    /    Name im Archiv"},
    {"FILES", "DATEIEN"},
    {"PLACES", "ORTE"},
    {"MOUNTED", "VOLUMEN"},
    {"BOOKMARKS", "LESEZEICHEN"},
    {"RECENT", "ZULETZT"},
    {"PREVIEW", "VORSCHAU"},
    {"< Back", "< Zurück"},
    {"Forward >", "Vorwärts >"},
    {"Up", "Hoch"},
    {"+ Folder", "+ Ordner"},
    {"Find", "Suchen"},
    {"Split", "Teilen"},
    {"Join", "Einzeln"},
    {" Actions ", " Aktionen "},
    {"Name", "Name"},
    {"Type", "Typ"},
    {"Size", "Größe"},
    {"Modified", "Geändert"},
    {"Created", "Erstellt"},
    {"Mode", "Modus"},
    {"Links", "Links"},
    {"Allocated", "Belegt"},
    {"Computer", "Rechner"},
    {"Home", "Persönlich"},
    {"Desktop", "Schreibtisch"},
    {"Documents", "Dokumente"},
    {"Downloads", "Downloads"},
    {"Volumes", "Laufwerke"},
    {"Trash", "Papierkorb"},
    {"Details", "Details"},
    {"Icons", "Symbole"},
    {"Compact", "Kompakt"},
    {"Folder", "Ordner"},
    {"File", "Datei"},
    {"Image", "Bild"},
    {"Text", "Text"},
    {"Link", "Verknüpfung"},
    {"Special", "Spezial"},
    {"Broken", "Defekt"},
    {"Mount", "Volumen"},
    {"System", "System"},
    {"Day", "Tag"},
    {"Night", "Nacht"},
    {"This folder is empty", "Dieser Ordner ist leer"},
    {"No matches", "Keine Treffer"},
    {"Reading folder...", "Ordner wird gelesen..."},
    {"Loading...    ", "Laden...    "},
    {" item", " Eintrag"},
    {" items", " Einträge"},
    {" selected", " ausgewählt"},
    {"    Partial listing", "    Unvollständige Liste"},
    {"File actions", "Dateiaktionen"},
    {"New folder", "Neuer Ordner"},
    {"New file", "Neue Datei"},
    {"New empty file", "Neue leere Datei"},
    {"Rename", "Umbenennen"},
    {"Open with", "Öffnen mit"},
    {"New window here", "Neues Fenster hier"},
    {"Move tab to next window", "Tab ins nächste Fenster"},
    {"Terminal here", "Terminal hier"},
    {"Terminal in selected folder", "Terminal im Ordner"},
    {"Open folder in new window", "Ordner in neuem Fenster"},
    {"Hash or calculate folder size", "Prüfsumme oder Ordnergröße"},
    {"Verify SHA-256", "SHA-256 prüfen"},
    {"Detail columns", "Detailspalten"},
    {"Folder opening behaviour", "Ordner öffnen"},
    {"Toggle preview pane", "Vorschau umschalten"},
    {"Inspect removable media", "Wechselmedien anzeigen"},
    {"Gallery", "Galerie"},
    {"Thumbnail policy", "Vorschaubilder"},
    {"Create from template", "Aus Vorlage erstellen"},
    {"Batch rename", "Mehrfach umbenennen"},
    {"Empty Trash", "Papierkorb leeren"},
    {"Undo last single Trash", "Letzte Löschung widerrufen"},
    {"Edit selected tags", "Schlagwörter bearbeiten"},
    {"Save this search", "Suche speichern"},
    {"Saved searches", "Gespeicherte Suchen"},
    {"Transfers", "Übertragungen"},
    {"Compare two files", "Dateien vergleichen"},
    {"Reopen tab", "Tab wieder öffnen"},
    {"Duplicate tab", "Tab duplizieren"},
    {"Select by pattern", "Nach Muster auswählen"},
    {"Invert selection", "Auswahl umkehren"},
    {"Duplicate here", "Hier duplizieren"},
    {"Label this bookmark", "Lesezeichen benennen"},
    {"Pin selected item", "Auswahl anheften"},
    {"Clear Recent", "Verlauf leeren"},
    {"Quick look", "Schnellansicht"},
    {"Properties", "Eigenschaften"},
    {"Copy", "Kopieren"},
    {"Copy as path", "Pfad kopieren"},
    {"Copy as URI", "URI kopieren"},
    {"Cut", "Ausschneiden"},
    {"Paste", "Einfügen"},
    {"Copy to folder", "In Ordner kopieren"},
    {"Move to folder", "In Ordner verschieben"},
    {"New sparse file", "Neue Sparse-Datei"},
    {"Create symbolic link", "Symbolischen Link erstellen"},
    {"Create hard link", "Harten Link erstellen"},
    {"Change permissions", "Zugriffsrechte ändern"},
    {"Search all indexed folders", "Alle Indexordner durchsuchen"},
    {"Change ownership", "Eigentümer ändern"},
    {"Toggle indexed location", "Indexordner umschalten"},
    {"Search indexed locations", "Indexordner durchsuchen"},
    {"Add to existing ZIP", "Zu ZIP hinzufügen"},
    {"Copy member out of archive", "Aus Archiv kopieren"},
    {"Add to ZIP?", "Zum ZIP-Archiv hinzufügen?"},
    {"Indexed locations updated. Alt+X searches them.",
     "Indexordner aktualisiert. Alt+X durchsucht die Ordner."},
    {"Archive password    /    Hidden    /    Esc cancels",
     "Archivpasswort    /    Versteckt    /    Esc bricht ab"},
    {"Media    /    M Mount   U Unmount   E Eject   P Power off",
     "Medien    /    M Einbinden   U Aushängen   E Auswerfen   P Ausschalten"},
    {"Create ZIP", "ZIP erstellen"},
    {"Extract archive", "Archiv entpacken"},
    {"Move to Trash", "In den Papierkorb"},
    {"Restore from Trash", "Wiederherstellen"},
    {"Delete permanently", "Endgültig löschen"},
    {"Search in subfolders", "In Unterordnern suchen"},
    {"Split view", "Geteilte Ansicht"},
    {"Toggle bookmark", "Lesezeichen umschalten"},
    {"Toggle private folder", "Privaten Ordner umschalten"},
    {"Change appearance", "Darstellung ändern"},
    {"Keyboard shortcuts", "Tastenkürzel"},
    {"Esc  Close", "Esc Schließen"},
    {" Enter  Confirm ", " Eingabe Bestätigen "},
    {" Enter  Apply ", " Eingabe Anwenden "},
    {" Esc Cancel ", " Abbrechen "},
    {" Enter Apply ", " Übernehmen "},
    {"F3 Quick look", "F3 Schnellansicht"},
    {"F1 Help    F2 Rename    F3 Preview    F4 Search    F6 Move    F8 Trash    F12 Actions",
     "F1 Hilfe   F2 Umbenennen   F3 Vorschau   F4 Suchen   F6 Verschieben   F8 Löschen   F12 "
     "Aktionen"},
    {"An operation is already running.", "Ein Vorgang läuft bereits."},
    {"Permission denied", "Zugriff verweigert"},
    {"Choose a folder.", "Ordner auswählen."},
    {"A destination already exists", "Das Ziel existiert bereits"},
    {"Completed", "Abgeschlossen"},
    {"Cancelled", "Abgebrochen"},
    {"This folder is unavailable.", "Dieser Ordner ist nicht verfügbar."},
    {"Item no longer exists", "Eintrag nicht mehr vorhanden"},
    {"Transfer completed", "Übertragung abgeschlossen"},
    {"Transfer failed", "Übertragung fehlgeschlagen"}};
constexpr InfiltratrI18nCatalog languages[] = {{"en", english, 1},
                                               {"de", german, sizeof german / sizeof *german}};
InfiltratrI18n catalogue{};
unsigned next(View &s) {
    unsigned lead = Byte(s.front());
    s.remove_prefix(1);
    if (lead < 128) return lead;
    unsigned n = lead < 194 ? 0 : lead < 224 ? 1 : lead < 240 ? 2 : lead < 245 ? 3 : 0;
    if (!n || s.size() < n) return 0x110000 + lead;
    unsigned scalar = lead & ((1u << (6 - n)) - 1);
    for (unsigned i = 0; i < n; i++) {
        if ((Byte(s[i]) & 192) != 128) return 0x110000 + lead;
        scalar = scalar * 64 + (Byte(s[i]) & 63);
    }
    if ((n == 2 && scalar < 2048) || (n == 3 && scalar < 65536) || scalar > 0x10ffff ||
        (scalar >= 0xd800 && scalar <= 0xdfff))
        return 0x110000 + lead;
    s.remove_prefix(n);
    return scalar;
}
unsigned weight(View &v, Alphabet order) {
    auto a = next(v);
    if (a >= 'A' && a <= 'Z') a += 32;
    if ((a >= 192 && a <= 214) || (a >= 216 && a <= 222)) a += 32;
    if (!v.empty() && Byte(v.front()) == 0xcc) {
        auto rest = v;
        unsigned m = next(rest);
        if (a == 'a' && (m == 0x30a || m == 0x308))
            a = m == 0x30a ? 229 : 228;
        else if (a == 'o' && m == 0x308)
            a = 246;
        else if (a == 'n' && m == 0x303)
            a = 241;
        if (m >= 0x300 && m <= 0x30c) v = rest;
    }
    if (order == Alphabet::Swedish) {
        if (a == 229) return 245;
        if (a == 228 || a == 230) return 246;
        if (a == 246 || a == 248) return 247;
    }
    if (order == Alphabet::Danish) {
        if (a == 230 || a == 228) return 245;
        if (a == 248 || a == 246) return 246;
        if (a == 229) return 247;
    }
    if (order == Alphabet::Spanish && a == 241) return 'n' * 2 + 1;
    if (a >= 224 && a <= 255) {
        constexpr char folds[] = "aaaaaaaceeeeiiiidnoooooxouuuuyty";
        a = unsigned(folds[a - 224]);
    }
    return a * 2;
}
} // namespace
View tr(View message) {
    if (!catalogue.catalogs) {
        infiltratr_i18n_init(&catalogue, languages, 2, "en");
        Name lang(language("LC_MESSAGES"));
        if (lang.good) infiltratr_i18n_set_locale(&catalogue, lang.c());
    }
    if (catalogue.locale[0] != 'd' || catalogue.locale[1] != 'e' || message.size() >= 512)
        return message;
    Line key(message);
    auto value = infiltratr_i18n_get(&catalogue, key.c());
    return value == key.c() ? message : View(value);
}
Alphabet current_alphabet() {
    auto code = part(language("LC_COLLATE"), 0, 2);
    if (code == "sv") return Alphabet::Swedish;
    if (code == "es") return Alphabet::Spanish;
    if (code == "da" || code == "no" || code == "nb") return Alphabet::Danish;
    for (auto locale : {"en", "de", "fr", "pt", "it", "nl"})
        if (code == locale) return Alphabet::Latin;
    return Alphabet::Bytewise;
}
int collate(View a, View b, Alphabet order) {
    if (order == Alphabet::Bytewise) return natural(a, b);
    auto x = a, y = b;
    while (!x.empty() && !y.empty()) {
        if (digit(x.front()) && digit(y.front())) {
            auto run = [](View &v) {
                size_t n = 0;
                while (n < v.size() && digit(v[n]))
                    ++n;
                auto d = part(v, 0, n);
                v.remove_prefix(n);
                while (!d.empty() && d.front() == '0')
                    d.remove_prefix(1);
                return d;
            };
            auto l = run(x), r = run(y);
            if (l.size() != r.size()) return l.size() < r.size() ? -1 : 1;
            if (int c = l.compare(r)) return c;
        } else {
            auto u = weight(x, order), v = weight(y, order);
            if (u != v) return u < v ? -1 : 1;
        }
    }
    if (!x.empty() || !y.empty()) return y.empty() ? 1 : -1;
    return natural(a, b);
}
} // namespace files
