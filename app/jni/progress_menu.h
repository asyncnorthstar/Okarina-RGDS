// Dialogs shared by Okarina.apk and the BananaOS shelf. Each response
// starts with the upper text (tabs separate lines), followed by one
// command and label per row. Only a confirmation carries a transfer token.
#pragma once

#include "progress.h"

namespace progress {
struct Menu {
  Transfer job;
  int language;
  bool android;
  bool card;
  string volume;

  string words(const char* en, const char* de, const char* fr, const char* es, const char* it) const {
    const char* text[] = {en, de, fr, es, it};
    return text[language >= 0 && language < 5 ? language : 0];
  }

  string kind(bool states) const {
    return states ? words("Save states", "Speicherpunkte", "États", "Estados", "Stati")
                  : words("In-game saves", "Spielstände", "Sauvegardes", "Partidas", "Salvataggi");
  }

  string error(Result status) const {
    switch (status) {
      case Result::done:
        return words("Copy verified", "Kopie geprüft", "Copie vérifiée", "Copia verificada", "Copia verificata");
      case Result::empty:
        return words("No data at the source", "Keine Daten an der Quelle", "Source vide",
                     "Origen vacío", "Origine vuota");
      case Result::space:
        return words("Not enough space at the destination", "Zu wenig Platz am Ziel",
                     "Espace insuffisant à destination", "Espacio insuficiente en el destino",
                     "Spazio insufficiente a destinazione");
      case Result::changed:
        return words("Files changed. Check again.", "Dateien geändert. Erneut prüfen.",
                     "Fichiers modifiés. Vérifiez à nouveau.", "Archivos modificados. Revisa de nuevo.",
                     "File modificati. Verifica di nuovo.");
      case Result::incomplete:
        return words("Incomplete or damaged data", "Daten unvollständig oder beschädigt",
                     "Données incomplètes ou endommagées", "Datos incompletos o dañados",
                     "Dati incompleti o danneggiati");
      case Result::incompatible:
        return words("Incompatible state", "Speicherpunkt nicht kompatibel", "État incompatible",
                     "Estado incompatible", "Stato incompatibile") + "\t" +
               words("Check the game, resolution and saves.", "Prüfe Spiel, Auflösung und Spielstände.",
                     "Vérifiez le jeu, la résolution et les sauvegardes.",
                     "Revisa el juego, la resolución y las partidas.", "Verifica gioco, risoluzione e salvataggi.");
      case Result::busy:
        return words("Start the game once and try again.", "Spiel einmal starten und erneut versuchen.",
                     "Lancez le jeu et réessayez.", "Inicia el juego y vuelve a intentarlo.",
                     "Avvia il gioco e riprova.");
      default:
        return words("Check storage access. Reinsert the same card and try again.",
                     "Speicherzugriff prüfen. Dieselbe Karte einlegen und erneut versuchen.",
                     "Vérifiez l'accès. Réinsérez la même carte et réessayez.",
                     "Revisa el acceso. Vuelve a insertar la misma tarjeta e inténtalo de nuevo.",
                     "Verifica l'accesso. Reinserisci la stessa scheda e riprova.");
    }
  }

  static string line(const Summary& data) {
    char date[32]{};
    struct tm tm;
    if (data.latest && localtime_r(&data.latest, &tm))
      strftime(date, sizeof date, "   /   %Y-%m-%d %H:%M", &tm);
    return std::to_string(data.count) + date;
  }

  string page(const string& request) const {
    const string back = words("Back", "Zurück", "Retour", "Volver", "Indietro");
    const string again = "\nmenu|" + back;
    const string internal = words("Internal", "Intern", "Interne", "Interno", "Interna");
    const string sd = words("SD card", "SD-Karte", "Carte SD", "Tarjeta SD", "Scheda SD") +
                      (volume.empty() ? "" : " " + volume);
    const string here = card ? sd : internal, other = card ? internal : sd;
    const string backup = words("Backup", "Sicherung", "Copie locale", "Copia local", "Copia locale");
    const string header = job.game + "   /   " + here;
    if (!job.connected() || !recover_live(job.active)) return error(Result::storage) + "\nback|" + back;

    if (request == "menu") {
      string screen = header;
      for (bool states : {false, true}) {
        Tree result;
        screen += "\t" + kind(states) + "   ";
        screen += result.read(job.active.live(states), states, true) ? line(result.summary)
                                                                    : error(Result::incomplete);
      }
      screen += "\nsaves|" + kind(false) + "\nstates|" + kind(true);
      return screen + "\nback|" + back;
    }

    const string type = request.substr(0, request.find(':'));
    const bool states = type == "states";
    if (!states && type != "saves") return error(Result::storage) + again;
    const string title = header + "\t" + kind(states);
    if (request == type) {
      string screen = title;
      screen += "\n" + type + ":backup|" +
                words("Back up", "Sichern", "Sauvegarder", "Crear copia", "Crea copia");
      screen += "\n" + type + ":restore|" +
                words("Restore", "Wiederherstellen", "Restaurer", "Restaurar", "Ripristina");
      if (android) screen += "\n" + type + ":copy|" +
          words("Copy from ", "Kopieren von ", "Copier depuis ", "Copiar de ", "Copia da ") + other;
      return screen + again;
    }

    const string op = request.substr(type.size() + 1);
    const string action = op.substr(0, op.find(':'));
    if (action == "copy" && (!android || job.other.empty())) return error(Result::storage) + again;
    const string pin = op == action ? "" : op.substr(action.size() + 1);
    Plan plan;
    Result result = transfer(job, states, action, pin, plan);
    if (result != Result::ready) return title + "\t\t" + error(result) + again;
    const string local = here + " / " + backup;
    const string source = action == "restore" ? local : action == "copy" ? other : here;
    const string dest = action == "backup" ? local : here;
    const string cancel = words("Cancel", "Abbrechen", "Annuler", "Cancelar", "Annulla");
    string screen = title + "\t\t" + words("From", "Von", "De", "De", "Da") + "   " +
                    source + "\t" + line(plan.source) + "\t" +
                    words("To", "Nach", "Vers", "A", "A") + "   " + dest + "\t" + line(plan.target);
    if (plan.target.occupied)
      screen += "\t\t" + words("Replace all destination data of this type?",
          "Alle Daten dieser Art am Ziel ersetzen?", "Remplacer toutes les données de ce type à destination ?",
          "¿Reemplazar todos los datos de este tipo en el destino?", "Sostituire tutti i dati di questo tipo a destinazione?");
    return screen + "\n" + type + "|" + cancel + "\n" + request + ":" + plan.token + "|" +
           (plan.target.occupied ? words("Replace", "Ersetzen", "Remplacer", "Reemplazar", "Sostituisci")
                                 : words("Copy", "Kopieren", "Copier", "Copiar", "Copia"));
  }
};
}  // namespace progress
