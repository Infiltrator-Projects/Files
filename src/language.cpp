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
    {"Checking item. Esc cancels.", "Eintrag wird geprüft. Esc bricht ab."},
    {"Checking location. Esc cancels.", "Ort wird geprüft. Esc bricht ab."},
    {"Choose a file or folder.", "Eine Datei oder einen Ordner auswählen."},
    {"Choose one search root before saving.", "Vor dem Speichern einen Suchordner auswählen."},
    {"Could not inspect this item", "Eintrag konnte nicht geprüft werden"},
    {"Could not run this file", "Datei konnte nicht ausgeführt werden"},
    {"Create TAR", "TAR erstellen"},
    {"Drop on an available Files window.", "Auf einem verfügbaren Files-Fenster ablegen."},
    {"Edit access ACL", "Zugriffs-ACL bearbeiten"},
    {"Edit default ACL", "Standard-ACL bearbeiten"},
    {"Enter activates    Tab moves    Esc returns to the list",
     "Eingabe aktiviert    Tab wechselt    Esc zurück zur Liste"},
    {"Group by kind or size", "Nach Art oder Größe gruppieren"},
    {"Invalid location.", "Ungültiger Ort."},
    {"Location timed out. Retry when available.",
     "Zeitüberschreitung. Erneut versuchen, sobald der Ort verfügbar ist."},
    {"No reader available.", "Kein Leseprozess verfügbar."},
    {"Open System Settings", "Systemeinstellungen öffnen"},
    {"Program started.", "Programm gestartet."},
    {"Refresh before bookmarking an unavailable item.",
     "Vor dem Setzen eines Lesezeichens die Ansicht aktualisieren."},
    {"Run is unavailable on this volume.", "Ausführen auf diesem Datenträger nicht verfügbar."},
    {"System Settings unavailable", "Systemeinstellungen nicht verfügbar"},
    {"Thumbnail size", "Vorschaubildgröße"},
    {"Unavailable", "Nicht verfügbar"},
    {"View or run", "Anzeigen oder ausführen"},
    {"Grouped by kind", "Nach Art gruppiert"},
    {"Grouped by size", "Nach Größe gruppiert"},
    {"Grouping off", "Gruppierung aus"},
    {"Small thumbnails", "Kleine Vorschaubilder"},
    {"Medium thumbnails", "Mittlere Vorschaubilder"},
    {"Large thumbnails", "Große Vorschaubilder"},
    {"Image thumbnails off", "Vorschaubilder aus"},
    {"Local thumbnails only", "Nur lokale Vorschaubilder"},
    {"Local and mounted network thumbnails", "Lokale und eingebundene Netzwerk-Vorschaubilder"},
    {"Default ACL    /    none removes inheritance",
     "Standard-ACL    /    none entfernt Vererbung"},
    {"Access ACL    /    u::rwx,g::r-x,o::---", "Zugriffs-ACL    /    u::rwx,g::r-x,o::---"},
    {"Origin or quarantine marker present. Automatic opening disabled.\n",
     "Herkunfts- oder Quarantänemerkmal vorhanden. Automatisches Öffnen deaktiviert.\n"},
    {"The content and filename indicate different types.\n",
     "Inhalt und Dateiname weisen auf unterschiedliche Typen hin.\n"},
    {"Enter or V   View without running\n", "Eingabe oder V   Anzeigen ohne Ausführen\n"},
    {"R            Run this file as your account\n",
     "R                Datei mit dem eigenen Konto ausführen\n"},
    {"Execution is unavailable for this item.\n",
     "Ausführung für diesen Eintrag nicht verfügbar.\n"},
    {"Esc          Cancel", "Esc              Abbrechen"},
    {"Storage I/O or verification failed. Check the device or network and inspect both locations",
     "E/A oder Prüfung fehlgeschlagen. Gerät oder Netzwerk und beide Orte prüfen."},
    {"Path           ", "Pfad           "},
    {"\nType           ", "\nTyp            "},
    {"\nSize           ", "\nGröße          "},
    {" bytes\nDisk usage     ", " Bytes\nBelegt         "},
    {" bytes", " Bytes"},
    {"\nPermissions    ", "\nRechte         "},
    {"\nOwner / group  ", "\nBes. / Gruppe  "},
    {"\nModified       ", "\nGeändert       "},
    {"\nDevice         ", "\nGerät          "},
    {"\nInode          ", "\nInode          "},
    {"\nCreated        ", "\nErstellt       "},
    {"\nVolume label   ", "\nBezeichnung    "},
    {"\nMounted at     ", "\nEingehängt in  "},
    {"\nFilesystem     ", "\nDateisystem    "},
    {" (read only)", " (schreibgeschützt)"},
    {" (remote)", " (entfernt)"},
    {" (removable)", " (wechselbar)"},
    {"\nDisplay        Gregorian fallback. System provider unavailable.",
     "\nAnzeige        Gregorianischer Ersatz. Systemanbieter nicht verfügbar."},
    {"\nTags           ", "\nSchlagwörter   "},
    {"\nBroken link", "\nDefekte Verknüpfung"},
    {"\nLink target    ", "\nVerweisziel    "},
    {"\nOriginal       ", "\nOriginal       "},
    {"Preparing image...", "Bild wird vorbereitet..."},
    {"Cannot open this file.", "Datei kann nicht geöffnet werden."},
    {"Read failed.", "Lesen fehlgeschlagen."},
    {"\n\n[Preview limited to 30,000 bytes]", "\n\n[Vorschau auf 30.000 Bytes begrenzt]"},
    {"Empty file", "Leere Datei"},
    {"application", "Anwendung"},
    {"frame", "Fenster"},
    {"label", "Beschriftung"},
    {"list", "Liste"},
    {"list item", "Listeneintrag"},
    {"menu item", "Menüeintrag"},
    {"page tab", "Karteireiter"},
    {"dialog", "Dialog"},
    {"entry", "Eingabefeld"},
    {"password text", "Passwortfeld"},
    {"button", "Schaltfläche"},
    {"status bar", "Statusleiste"},
    {", focused", ", fokussiert"},
    {", selected", ", ausgewählt"},
    {", busy", ", beschäftigt"},
    {", unavailable", ", nicht verfügbar"},
    {" of ", " von "},
    {"Desktop request ", "Systemanfrage "},
    {"waiting for storage, ", "Warten auf Laufwerk, "},
    {"paused, ", "angehalten, "},
    {"flushing, ", "Daten werden geschrieben, "},
    {"Reading folder", "Ordner wird gelesen"},
    {"Broken link", "Defekte Verknüpfung"},
    {"Regular file", "Reguläre Datei"},
    {"Symbolic link", "Symbolische Verknüpfung"},
    {"Special item", "Spezialdatei"},
    {"Unknown", "Unbekannt"},
    {"[ Folder ]", "[ Ordner ]"},
    {"[ Link ]", "[ Verweis ]"},
    {"Enlarge the window to use Files", "Fenster zur Verwendung von Dateien vergrößern"},
    {"Net ", "Netz "},
    {"Rem ", "Wechsel "},
    {"mount", "einhängen"},
    {"unmount", "aushängen"},
    {"power-off", "ausschalten"},
    {"eject", "auswerfen"},
    {"connect", "verbinden"},
    {"sparse", "dünn belegte Datei"},
    {"hard-link", "hart verknüpfen"},
    {"symlink", "symbolisch verknüpfen"},
    {"permissions", "Rechte ändern"},
    {"batch-rename", "mehrere umbenennen"},
    {"template", "Vorlage"},
    {"ownership", "Besitzer ändern"},
    {"archive-copy", "aus Archiv kopieren"},
    {"archive-add", "zu Archiv hinzufügen"},
    {" removed", " entfernt"},
    {" so far", " bisher"},
    {"Action    ", "Vorgang    "},
    {"Source    ", "Quelle    "},
    {"Target    ", "Ziel    "},
    {"Retained at    ", "Aufbewahrt unter    "},
    {"\nInspect the source and destination.", "\nQuelle und Ziel prüfen."},
    {"\nDestination published. Check both locations before retrying.",
     "\nZiel angelegt. Vor einem weiteren Versuch beide Orte prüfen."},
    {"\nCannot preserve source metadata. Check timestamps, permissions, owner, ACLs and "
     "attributes.",
     "\nMetadaten nicht übertragbar. Zeit, Rechte, Eigentümer, ACLs und Attribute prüfen."},
    {"\nCheck the destination's name length, characters and path restrictions.",
     "\nNamenslänge, Zeichen und Pfadbeschränkungen des Ziels prüfen."},
    {"\nThe required operation is unavailable. Files will not substitute an unsafe overwrite.",
     "\nVorgang nicht verfügbar. Unsicheres Überschreiben ist gesperrt."},
    {"Search selected folders", "Markierte Ordner durchsuchen"},
    {"Select folders only.", "Nur Ordner auswählen."},
    {"Select up to 32 folders in this location.", "Bis zu 32 Ordner hier auswählen."},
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
    {"A requested location could not be opened.",
     "Ein angeforderter Ort konnte nicht geöffnet werden."},
    {"The previous session is unreadable. It will be preserved.",
     "Die letzte Sitzung ist nicht lesbar und bleibt erhalten."},
    {"Cannot inspect the journal. Check permissions or active operations.",
     "Protokoll nicht lesbar. Zugriffsrechte und laufende Vorgänge prüfen."},
    {"Unfinished operations   /   Check both locations before proceeding",
     "Offene Vorgänge   /   Vor dem Fortfahren beide Orte prüfen"},
    {"This window has reached 16 tabs.", "Dieses Fenster hat bereits 16 Tabs."},
    {"Worker stopped. Inspect both locations and the journal.",
     "Vorgang abgebrochen. Beide Orte und das Protokoll prüfen."},
    {"Desktop request stopped", "Desktop-Anfrage beendet"},
    {"Session could not be saved.", "Sitzung konnte nicht gespeichert werden."},
    {"Open a graphical session to use multiple windows.",
     "Mehrere Fenster erfordern eine grafische Sitzung."},
    {"Wait for the active tab to finish loading and transferring.",
     "Warten, bis der aktive Tab fertig geladen und die Übertragung beendet ist."},
    {"The selected item changed. Refreshing.", "Auswahl geändert. Ansicht wird aktualisiert."},
    {"Choose up to 512 items.", "Bis zu 512 Einträge auswählen."},
    {"Select items in their original folder first.",
     "Einträge zuerst im ursprünglichen Ordner auswählen."},
    {"Select a single item.", "Einen Eintrag auswählen."},
    {"Sparse file    /    Size in bytes, a space, then the name",
     "Sparse-Datei    /    Größe in Bytes, Leerzeichen, Name"},
    {"Rename pattern    /    {stem} {ext} {nnn} {date} {upper}",
     "Namensmuster    /    {stem} {ext} {nnn} {date} {upper}"},
    {"New hard link", "Neuer harter Link"},
    {"New symbolic link", "Neuer symbolischer Link"},
    {"Permissions    /    Octal mode", "Berechtigungen    /    Oktale Angabe"},
    {"Finish active operations first.", "Laufende Vorgänge zuerst abschließen."},
    {"Choose an available destination.", "Ein verfügbares Ziel auswählen."},
    {"Insufficient memory.", "Zu wenig Speicher."},
    {"Cannot secure password memory.", "Passwortspeicher konnte nicht geschützt werden."},
    {"Could not start file operation.", "Dateivorgang konnte nicht gestartet werden."},
    {"Choose an available file or folder.", "Eine verfügbare Datei oder einen Ordner auswählen."},
    {"Archive inspection failed", "Archivprüfung fehlgeschlagen"},
    {"Inspection stopped", "Prüfung beendet"},
    {"Original location occupied", "Ursprünglicher Ort belegt"},
    {"Destination conflict", "Zielkonflikt"},
    {"Enter a valid value.", "Gültigen Wert eingeben."},
    {"Shorten the search.", "Suchbegriff kürzen."},
    {"Enter an action and a /dev device.", "Eine Aktion und ein Gerät unter /dev eingeben."},
    {"Detail columns updated.", "Detailspalten aktualisiert."},
    {"Expected type:11,size:14,date:26 or other field widths from 6 to 48.",
     "Beispiel type:11,size:14,date:26 oder andere Breiten von 6 bis 48."},
    {"Tags updated.", "Schlagwörter aktualisiert."},
    {"Saved search updated.", "Gespeicherte Suche aktualisiert."},
    {"Unknown saved search.", "Gespeicherte Suche unbekannt."},
    {"No items renamed", "Keine Einträge umbenannt"},
    {"Review all proposed names    /    Enter applies",
     "Neue Namen prüfen    /    Eingabe übernimmt"},
    {"Select a regular template in ~/Templates.",
     "Eine reguläre Vorlagendatei in ~/Templates auswählen."},
    {"Create from template    /    New filename", "Aus Vorlage erstellen    /    Neuer Dateiname"},
    {"Expected 64 hexadecimal characters.", "64 Hexadezimalzeichen erforderlich."},
    {"Invalid bookmark label.", "Ungültige Lesezeichenbezeichnung."},
    {"Enter numeric UID:GID.", "UID:GID als Zahlen eingeben."},
    {"Enter an octal mode such as 640.", "Oktale Berechtigung wie 640 eingeben."},
    {"Invalid size.", "Ungültige Größe."},
    {"Enter one name without a slash.", "Einen Namen ohne Schrägstrich eingeben."},
    {"Bookmark list full.", "Lesezeichenliste voll."},
    {"Bookmarked.", "Lesezeichen gesetzt."},
    {"Bookmark removed.", "Lesezeichen entfernt."},
    {"Bookmark label", "Lesezeichenname"},
    {"This location is unavailable. Its reference has been kept.",
     "Ort nicht verfügbar. Verweis bleibt erhalten."},
    {"Trash unavailable.", "Papierkorb nicht verfügbar."},
    {"No recently closed tabs.", "Keine kürzlich geschlossenen Tabs."},
    {"Choose a regular file.", "Eine reguläre Datei auswählen."},
    {"No associated program   /   Preview", "Keine Anwendung zugeordnet   /   Vorschau"},
    {"Open with    /    Ctrl+Enter sets the default",
     "Öffnen mit    /    Strg+Eingabe legt den Standard fest"},
    {"Could not open the file", "Datei konnte nicht geöffnet werden"},
    {"Trash is empty.", "Papierkorb ist leer."},
    {"Empty Trash permanently?", "Papierkorb endgültig leeren?"},
    {"Copy or cut items here before adding a transfer.",
     "Zuerst Einträge kopieren oder ausschneiden."},
    {"The transfer queue is full.", "Warteschlange ist voll."},
    {"Destination unavailable.", "Ziel nicht verfügbar."},
    {"Already moving those items.", "Diese Einträge werden bereits verschoben."},
    {"Already queued.", "Bereits vorgemerkt."},
    {"Insufficient memory for a transfer.", "Zu wenig Speicher für eine Übertragung."},
    {"Queued transfer. Ctrl+Shift+P shows pending transfers.",
     "Übertragung vorgemerkt. Strg+Umschalt+P zeigt die Warteschlange."},
    {"Transfers    /    Delete removes the last waiting job",
     "Übertragungen    /    Entf entfernt den letzten wartenden Auftrag"},
    {"Item changed. Refresh the folder.", "Eintrag geändert. Ordner aktualisieren."},
    {"Transfers are waiting. Ctrl+Shift+P opens the queue.",
     "Übertragungen warten. Strg+Umschalt+P öffnet die Warteschlange."},
    {"Password too long or unsupported character.",
     "Passwort zu lang oder Zeichen nicht unterstützt."},
    {"No compatible file list on the desktop clipboard.",
     "Keine kompatible Dateiliste in der Zwischenablage."},
    {"Confirm the action and device    /    Enter requests OS authorisation",
     "Aktion und Gerät bestätigen    /    Eingabe fordert Systemfreigabe an"},
    {"Replace existing items?", "Vorhandene Einträge ersetzen?"},
    {"Trash is unavailable.", "Papierkorb nicht verfügbar."},
    {"Cancelled.", "Abgebrochen."},
    {"Select a folder.", "Ordner auswählen."},
    {"Mark two regular files for comparison.", "Zwei reguläre Dateien zum Vergleichen markieren."},
    {"File comparison", "Dateivergleich"},
    {"Files   /   Keyboard shortcuts", "Dateien   /   Tastenkürzel"},
    {"The symbolic link target is unavailable.", "Ziel des symbolischen Links nicht verfügbar."},
    {"Target unavailable.", "Ziel nicht verfügbar."},
    {"Location    /    Ctrl+U clears", "Ort    /    Strg+U leert das Feld"},
    {"Unable to change exclusions. Check parent exclusions and permissions.",
     "Ausschlüsse nicht änderbar. Übergeordnete Regeln und Rechte prüfen."},
    {"Select   /   *.txt   file:   dir:   >4096   uid:   since:   before:",
     "Auswahl   /   *.txt   file:   dir:   >4096   uid:   since:   before:"},
    {"Recent history cleared.", "Verlauf gelöscht."},
    {"Detail order and widths    /    type size date created mode owner links used",
     "Spaltenfolge und Breiten    /    type size date created mode owner links used"},
    {"Default view saved.", "Standardansicht gespeichert."},
    {"Not enough free tabs for all selected folders.",
     "Zu wenig freie Tabs für die ausgewählten Ordner."},
    {"Select available folders only.", "Nur verfügbare Ordner auswählen."},
    {"Search this folder", "Diesen Ordner durchsuchen"},
    {"Wait for the active operation, or press Esc to cancel.",
     "Auf den laufenden Vorgang warten oder mit Esc abbrechen."},
    {"SHA-256 to verify", "SHA-256-Prüfsumme"},
    {"Template filename in ~/Templates", "Vorlagendatei in ~/Templates"},
    {"No recent single Trash operation.", "Kein einzelner Papierkorbvorgang im Verlauf."},
    {"Select up to 512 items.", "Bis zu 512 Einträge auswählen."},
    {"Replace tags   /   comma separated   /   clear to remove",
     "Schlagwörter ersetzen   /   Kommagetrennt, leer zum Entfernen"},
    {"Run a search or apply a filter first.", "Zuerst eine Suche oder einen Filter anwenden."},
    {"Save or update this search by name", "Suche unter einem Namen speichern oder aktualisieren"},
    {"No saved searches.", "Keine gespeicherten Suchen."},
    {"Reading the desktop clipboard...", "Zwischenablage wird gelesen..."},
    {"Copy or cut some items first.", "Zuerst Einträge kopieren oder ausschneiden."},
    {"Paste refused. Use a list of available local file URIs.",
     "Einfügen abgelehnt. Liste verfügbarer lokaler Datei-URIs verwenden."},
    {"Select one item to link.", "Einen Eintrag zum Verknüpfen auswählen."},
    {"Destination is too long.", "Zielpfad zu lang."},
    {"Drop one file or folder into the ZIP at a time.",
     "Eine Datei oder einen Ordner pro Vorgang ins ZIP-Archiv ziehen."},
    {"Select a valid folder.", "Gültigen Ordner auswählen."},
    {"Open another tab or an available window first.",
     "Zuerst einen weiteren Tab oder ein Fenster öffnen."},
    {"Cannot open this folder in a window.", "Ordner kann nicht in einem Fenster geöffnet werden."},
    {"Tab moved here.", "Tab hierher verschoben."},
    {"Tab moved to another window.", "Tab in ein anderes Fenster verschoben."},
    {"Cannot read private exclusions. Search and Recent are disabled",
     "Private Ausschlüsse nicht lesbar. Suche und Verlauf sind deaktiviert"},
    {"There is no space left", "Kein Speicherplatz mehr"},
    {"Choose a folder", "Ordner auswählen"},
    {"Invalid name or destination", "Ungültiger Name oder Zielort"},
    {"The device or its media is unavailable", "Gerät oder Medium nicht verfügbar"},
    {"Read-only location", "Schreibgeschützter Ort"},
    {"Cannot follow this symbolic link", "Symbolischem Link kann nicht gefolgt werden"},
    {"The journal is busy or requires inspection", "Protokoll belegt oder Prüfung erforderlich"},
    {"Cannot cross a mount here", "Dateisystemgrenze kann hier nicht überschritten werden"},
    {"Path too long", "Pfad zu lang"},
    {"The operation exceeds its safety limit", "Sicherheitsgrenze überschritten"},
    {"Unsupported operation", "Vorgang nicht unterstützt"},
    {"Invalid or damaged input", "Eingabe ungültig oder beschädigt"},
    {"An item changed during the operation", "Eintrag während des Vorgangs geändert"},
    {"Write or verification failed. Inspect both locations",
     "Schreibvorgang oder Prüfung fehlgeschlagen. Beide Orte prüfen"},
    {"The operation could not be completed", "Vorgang konnte nicht abgeschlossen werden"},
    {"Device busy. Finish transfers, close files and leave folders on this drive, then retry. "
     "Nothing was forced.",
     "Gerät belegt. Übertragungen beenden, Dateien schließen, Ordner auf dem Laufwerk verlassen "
     "und erneut versuchen. Es wurde nichts erzwungen."},
    {"The desktop service or requested operation is unavailable.",
     "Desktopdienst oder angeforderter Vorgang nicht verfügbar."},
    {"The operating system denied this request.",
     "Das Betriebssystem hat diese Anfrage abgelehnt."},
    {"The device is already mounted.", "Gerät bereits eingebunden."},
    {"The provider could not complete the request. Check the device or connection.",
     "Anbieter konnte die Anfrage nicht abschließen. Gerät oder Verbindung prüfen."},
    {"Choose a /dev device or a network URI without credentials.",
     "Ein Gerät unter /dev oder eine Netzwerk-URI ohne Anmeldedaten auswählen."},
    {"Navigate\nEnter opens a folder or previews a file. Backspace goes up.\nAlt+Left / Right goes "
     "back and forward. Ctrl+L edits a path.\nCtrl+T opens a tab, Ctrl+W closes it. Ctrl+PageUp / "
     "PageDown switches tabs.\nF9 splits the view. Tab changes the active side.\n\nFind\nCtrl+F "
     "filters this folder. F4 searches below it. Esc clears.\nUse =name, *.txt, file:notes, "
     "dir:work, text:words or >4096 and <4096 for size.\nUse dup: for duplicates, uid:1000, since: "
     "or before: with Unix seconds.\nAlt+U adds or removes this index root. Alt+X searches all "
     "indexed locations.\nF11 compares two selected files.\nEnter reveals a search result in its "
     "parent folder.\n\nCtrl+P excludes this folder from search and Recent, or removes its "
     "exclusion.\nOrganise\nInsert toggles selection. Shift+arrows extends it. Ctrl+A selects "
     "all.\nCtrl+C / X / V copies, cuts and pastes inside Files. F2 renames.\nF7 creates a folder. "
     "F8 moves to Trash. Ctrl+U restores.\nF3 previews a file. Alt+Enter shows "
     "properties.\n\nAlt+J opens device actions. Alt+O changes ownership.\nAlt+Z adds to a ZIP. "
     "Alt+A copies one member out of an archive.\nAppearance\nCtrl+1, 2 or 3 changes view. Ctrl+B "
     "toggles Places. Ctrl+H shows hidden files.\nF10 changes the theme. Ctrl+G sorts folders "
     "first. Ctrl+I toggles extensions.\nF5 refreshes. F12 opens the action menu. Ctrl+Q quits.",
     "Navigation\nEingabe öffnet einen Ordner oder die Vorschau. Rücktaste geht nach "
     "oben.\nAlt+Links / Rechts geht zurück und vor. Strg+L bearbeitet den Pfad.\nStrg+T öffnet "
     "einen Tab, Strg+W schließt ihn. Strg+Bild hoch / ab wechselt Tabs.\nF9 teilt die Ansicht. "
     "Tab wechselt die aktive Seite.\n\nSuchen\nStrg+F filtert diesen Ordner. F4 sucht in "
     "Unterordnern. Esc löscht den Filter.\nBeispiele sind =name, *.txt, file:notes, dir:work, "
     "text:wort, >4096 und <4096.\ndup: sucht Duplikate. uid:1000, since: und before: filtern nach "
     "Eigentümer oder Unix-Zeit.\nAlt+U schaltet den Indexordner um. Alt+X durchsucht alle "
     "Indexordner.\nF11 vergleicht zwei markierte Dateien.\nEingabe zeigt einen Treffer im "
     "übergeordneten Ordner.\n\nStrg+P schaltet den Ausschluss dieses Ordners von Suche und "
     "Verlauf um.\nOrganisieren\nEinfg ändert die Markierung. Umschalt+Pfeile erweitert sie. "
     "Strg+A wählt alles.\nStrg+C / X / V kopiert, schneidet aus und fügt ein. F2 benennt um.\nF7 "
     "erstellt einen Ordner. F8 verschiebt in den Papierkorb. Strg+U stellt wieder her.\nF3 zeigt "
     "die Vorschau. Alt+Eingabe zeigt Eigenschaften.\nAlt+J öffnet die Geräteaktionen. Alt+O "
     "ändert den Eigentümer.\nAlt+Z fügt einem ZIP-Archiv etwas hinzu. Alt+A kopiert eine Datei "
     "aus einem Archiv.\n\nDarstellung\nStrg+1, 2 oder 3 ändert die Ansicht. Strg+B schaltet Orte "
     "um. Strg+H zeigt versteckte Dateien.\nF10 ändert das Design. Strg+G sortiert Ordner zuerst. "
     "Strg+I schaltet Erweiterungen um.\nF5 aktualisiert. F12 öffnet das Aktionsmenü. Strg+Q "
     "beendet Dateien."},
    {"Operation stopped", "Vorgang gestoppt"},
    {"Password not accepted. Try again or Esc to cancel",
     "Passwort abgelehnt. Erneut versuchen oder mit Esc abbrechen"},
    {" completed", " abgeschlossen"},
    {" skipped", " übersprungen"},
    {" without source attributes", " ohne Quellattribute"},
    {"    Paused   Space resumes", "    Angehalten   Leertaste setzt fort"},
    {"    Flushing to disk", "    Wird auf Datenträger geschrieben"},
    {"    Space pauses   Esc cancels", "    Leertaste pausiert   Esc bricht ab"},
    {"Waiting for desktop authorisation    ", "Warten auf Systemfreigabe    "},
    {"Waiting for storage   ", "Warten auf Laufwerk   "},
    {" waiting    ", " warten    "},
    {"Inspecting", "Prüfung"},
    {"Folder totals", "Ordnersummen"},
    {"Source", "Quelltext"},
    {"File SHA-256 verified", "SHA-256 der Datei bestätigt"},
    {"File SHA-256", "SHA-256 der Datei"},
    {"SHA-256 does not match.", "SHA-256 stimmt nicht überein."},
    {"Search   ", "Suche   "},
    {"Filter   ", "Filter   "},
    {"copy", "kopieren"},
    {"move", "verschieben"},
    {"folder", "Ordner"},
    {"new-file", "Datei"},
    {"rename", "umbenennen"},
    {"delete", "löschen"},
    {"extract", "entpacken"},
    {"zip", "archivieren"},
    {"trash", "in den Papierkorb"},
    {"restore", "wiederherstellen"},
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
View message_locale() {
    auto locale = language("LC_MESSAGES");
    return locale.empty() ? View("C") : locale;
}
View tr(View message) {
    if (!catalogue.catalogs) {
        infiltratr_i18n_init(&catalogue, languages, 2, "en");
        Name lang(message_locale());
        if (lang.good) infiltratr_i18n_set_locale(&catalogue, lang.c());
    }
    if (catalogue.locale[0] != 'd' || catalogue.locale[1] != 'e' || message.size() >= 4096)
        return message;
    Path key(message);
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
                while (n < v.size() && digit(v[n])) ++n;
                auto d = part(v, 0, n);
                v.remove_prefix(n);
                while (!d.empty() && d.front() == '0') d.remove_prefix(1);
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
