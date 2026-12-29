// Okarina.apk. Both panels overlay the existing SurfaceViews, so the player
// keeps its surfaces while the import and graphics preparation are visible.
package dev.okarina.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.os.SystemClock;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;

import java.io.File;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

final class Launcher {
    static native int[] displaySettings(String path, boolean dds);
    private static native int flashDuration();
    private static native String identify(String path);
    private static native int paint(Bitmap target, boolean top, String label, String[] guide, int phase,
                                    int done, int total, long elapsed, int finish);

    private final Main app;
    private final SharedPreferences prefs;
    private final String installedVersion;
    private final Panel[] panels = new Panel[2];
    private final List<File> files = new ArrayList<>();
    private final List<String> regions = new ArrayList<>();
    private final List<Integer> buttons = new ArrayList<>();
    private int language, selected;
    private String model, error = "", invalidName = "", actions = "";
    private boolean automatic, folderUnavailable, waitingForRom;
    private File importRoot;
    private String[] guide;
    private SharedFolder.Volumes volumes;
    private String[] locations;
    private int locationIndex;
    private boolean pauseAfterPicker;
    private Runnable accept;
    private GameStore.Original original;
    private Thread verification;
    private boolean confirmingDelete, showingProgress;
    // reset() ends the lifetime of every action, even when the next
    // screen uses the same button or row.
    private int heldKeys, touchedAction;
    private int phase = -1, done, total;
    private long opened, finished = -1;
    private final Runnable play = this::automaticStart;

    Launcher(Main app) {
        this.app = app;
        try {
            installedVersion = "v" + app.getPackageManager().getPackageInfo(app.getPackageName(), 0).versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            throw new AssertionError(e);
        }
        prefs = app.getSharedPreferences("launcher", Context.MODE_PRIVATE);
        int index = java.util.Arrays.asList("en", "de", "fr", "es", "it")
                .indexOf(Locale.getDefault().getLanguage());
        language = prefs.getInt("language", Math.max(0, index));
    }

    private String words(String... choices) { return choices[language]; }

    private final class Panel extends View {
        final boolean top;
        Bitmap frame;
        String label = "";
        int row;

        Panel(Context context, boolean top) {
            super(context);
            this.top = top;
            setVisibility(GONE);
            setClickable(true);
        }

        @Override protected void onDraw(Canvas canvas) {
            if (frame == null || frame.getWidth() != getWidth() || frame.getHeight() != getHeight()) {
                frame = Bitmap.createBitmap(getWidth(), getHeight(), Bitmap.Config.ARGB_8888);
                // The two displays can have different densities. Coordinates
                // for both drawing and touch are already in physical pixels.
                frame.setDensity(Bitmap.DENSITY_NONE);
            }
            long now = SystemClock.uptimeMillis();
            row = paint(frame, top, label, top ? guide : null, phase, done, total, now - opened,
                        finished < 0 ? -1 : (int)(now - finished));
            canvas.drawBitmap(frame, 0, 0, null);
            if (phase >= 0) postInvalidateDelayed(40);
        }

        @Override public void onWindowFocusChanged(boolean focused) {
            super.onWindowFocusChanged(focused);
            if (!focused) cancelGestures();
        }

        @Override public boolean onTouchEvent(MotionEvent event) {
            if (top || row <= 0 || phase >= 0) return true;
            int y = (int) event.getY() - getHeight() / 16;
            int index = y < 0 ? -1 : y / row;
            // Pausing replaces SELECT with START on the same row.
            int action = index >= 0 && index < buttons.size() ? buttons.get(index) : 0;
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    pauseCountdown();
                    touchedAction = action;
                    break;
                case MotionEvent.ACTION_UP:
                    boolean matched = action != 0 && action == touchedAction;
                    touchedAction = 0;
                    if (matched) press(action);
                    break;
                case MotionEvent.ACTION_POINTER_DOWN:
                case MotionEvent.ACTION_CANCEL:
                    touchedAction = 0;
                    break;
            }
            return true;
        }

        void show(String text) {
            label = text;
            setVisibility(VISIBLE);
            invalidate();
        }
    }

    View panel(Context context, int screen) {
        return panels[screen] = new Panel(context, screen == 0);
    }

    private void stopTimer() {
        panels[0].removeCallbacks(play);
        automatic = false;
    }

    void pause() {
        if (verification != null) verification.interrupt();
        cancelGestures();
        pauseCountdown();
    }

    private void pauseCountdown() {
        if (automatic) {
            stopTimer();
            menu();
        }
    }

    private void cancelGestures() {
        heldKeys = touchedAction = 0;
    }

    void hide() {
        update = null;
        reset();
        locations = null;
        volumes = null;
        stopTimer();
        for (Panel p : panels) {
            p.setVisibility(View.GONE);
            p.frame = null;
        }
        phase = -1;
        finished = -1;
    }

    private void button(int bit, String caption) {
        buttons.add(bit);
        actions += (actions.isEmpty() ? "" : "\n") + caption;
    }

    private void reset() {
        cancelGestures();
        showingProgress = false;
        guide = null;
        original = null;
        waitingForRom = false;
        actions = "";
        buttons.clear();
        accept = null;
    }

    private void show(String message) {
        panels[0].show("OKARINA " + installedVersion + "   /   " + model + (guide == null ? "\n\n" + message : ""));
        panels[1].show(actions);
    }

    void storage(boolean dds, Runnable request) {
        model = dds ? "RG DDS" : "RG DS";
        reset();
        button(Input.A, "A  " + words("Allow access", "Zugriff erlauben", "Autoriser", "Permitir", "Consenti"));
        button(Input.B, "B  " + words("Back", "Zurueck", "Retour", "Volver", "Indietro"));
        accept = request;
        show("Okarina-RGDS/\n\n" + words(
                "Allow All files access for your game and saves, then return to Okarina.",
                "Erlaube den Zugriff auf alle Dateien fuer Spiel und Spielstaende. Kehre dann zu Okarina zurueck.",
                "Autorisez l'acces a tous les fichiers pour le jeu et les sauvegardes, puis revenez ici.",
                "Permite el acceso a todos los archivos para el juego y las partidas. Vuelve a Okarina.",
                "Consenti accesso a tutti i file per il gioco e i salvataggi, poi torna a Okarina."));
    }

    String volumeId() { return prefs.getString("volume", null); }

    private String gameKey(String key) {
        String id = volumeId();
        return id == null || SharedFolder.Volumes.INTERNAL.equals(id) ? key : key + "." + id;
    }

    private String locationName(String id) {
        if (id == null || SharedFolder.Volumes.INTERNAL.equals(id))
            return words("Internal storage", "Interner Speicher", "Stockage interne",
                    "Memoria interna", "Memoria interna");
        return cardLabel() + " " + id;
    }

    private String cardLabel() {
        return words("SD card", "SD-Karte", "Carte SD", "Tarjeta SD", "Scheda SD");
    }

    void storageError(boolean dds, String reason) {
        model = dds ? "RG DDS" : "RG DS";
        reset();
        search();
        button(Input.Y, "Y  " + storageLabel());
        button(Input.B, "B  " + words("Back", "Zurueck", "Retour", "Volver", "Indietro"));
        show(locationName(volumeId()) + "\n\n" + reason);
    }

    void locations(SharedFolder.Volumes available, boolean dds) {
        stopTimer();
        model = dds ? "RG DDS" : "RG DS";
        volumes = available;
        locations = volumes.ids();
        locationIndex = Math.max(0, java.util.Arrays.asList(locations).indexOf(volumeId()));
        locationMenu();
    }

    private String freeSpace(long bytes) {
        long mb = bytes / GameImport.MB;
        String amount = mb < 1000 ? mb + " MB"
                : mb / 1000 + (language == 0 ? "." : ",") + mb / 100 % 10 + " GB";
        return amount + " " + words("free", "frei", "libres", "libres", "liberi");
    }

    private String spaceSummary(String selectedId, String cardId, File cardRoot, boolean picker) {
        boolean onCard = !SharedFolder.Volumes.INTERNAL.equals(selectedId);
        long internal = app.getFilesDir().getUsableSpace();
        long card = cardRoot == null ? 0 : cardRoot.getUsableSpace();
        String summary;
        if (picker) {
            summary = (onCard ? "  " : "> ") + locationName(SharedFolder.Volumes.INTERNAL)
                    + "  " + freeSpace(internal);
            if (cardId != null)
                summary += "\n" + (onCard ? "> " : "  ") + locationName(cardId) + "  " + freeSpace(card);
            summary += "\n";
        } else {
            summary = (onCard ? "SD " + freeSpace(card) + " / " : "") + freeSpace(internal)
                    + " " + words("internal", "intern", "internes", "internos", "interni");
        }
        summary += "\n" + words("Install (excl. ROM)", "Installation (ohne ROM)",
                "Installation (hors ROM)", "Instalacion (sin ROM)", "Installazione (senza ROM)")
                + "\n" + (onCard ? GameImport.CARD_BYTES / GameImport.MB + " MB SD + " : "")
                + GameImport.internalBytes(onCard) / GameImport.MB + " MB "
                + words("internal", "intern", "internes", "internos", "interni");
        if (!GameImport.hasRoom(onCard, internal, card))
            summary += "\n" + words("Not enough space to install", "Zu wenig Platz zum Installieren",
                    "Espace insuffisant", "Espacio insuficiente", "Spazio insufficiente");
        return summary;
    }

    private String selectedSpace(File root) {
        String id = volumeId();
        boolean card = !SharedFolder.Volumes.INTERNAL.equals(id);
        return spaceSummary(id, null, card ? root : null, false);
    }

    private void locationMenu() {
        reset();
        String id = locations[locationIndex];
        String saved = volumeId();
        String card = locations.length == 1 ? null : locations[Math.max(1, locationIndex)];
        String title = words("ROM, game data and saves", "ROM, Spieldaten und Spielstaende", "ROM, jeu et sauvegardes",
                "ROM, juego y partidas", "ROM, gioco e salvataggi") + "\n"
                + spaceSummary(id, card, card == null ? null : volumes.resolve(card), true);
        if (saved != null && !java.util.Arrays.asList(locations).contains(saved)) {
            title = locationName(saved) + " " + words("unavailable", "nicht verfuegbar",
                    "indisponible", "no disponible", "non disponibile") + "\n" + title;
        } else if (locations.length == 1) {
            title += "\n" + words("No writable SD card", "Keine beschreibbare SD-Karte",
                    "Aucune carte SD accessible", "Sin tarjeta SD disponible", "Scheda SD non disponibile");
        } else {
            title += "\n" + words("Files stay where they are.", "Dateien werden nicht verschoben.",
                    "Les fichiers restent en place.", "Los archivos no se mueven.",
                    "I file non vengono spostati.");
        }
        // Each action must fit a single row for touch hit testing.
        button(Input.A, "A  " + words("Confirm", "Bestaetigen", "Confirmer", "Confirmar", "Conferma"));
        if (locations.length > 1)
            button(Input.R, "L/R  " + storageLabel());
        button(Input.Y, "Y  " + words("Refresh", "Aktualisieren", "Actualiser", "Actualizar", "Aggiorna"));
        languageAndExit();
        accept = () -> {
            prefs.edit().putString("volume", id).apply();
            pauseAfterPicker = true;
            app.scanAgain();
        };
        show(title);
    }

    private String storageLabel() {
        return words("Storage", "Speicherort", "Stockage", "Almacenamiento", "Memoria");
    }

    private void languageAndExit() {
        button(Input.X, "X  " + words("Language", "Sprache", "Langue", "Idioma", "Lingua"));
        button(Input.B, "B  " + words("Back", "Zurueck", "Retour", "Volver", "Indietro"));
    }

    boolean visible() {
        return panels[0] != null && panels[0].getVisibility() == View.VISIBLE;
    }

    void open(File folder, boolean installed, boolean dds) {
        model = dds ? "RG DDS" : "RG DS";
        reset();
        importRoot = folder.getParentFile();
        if (volumeId() == null)
            prefs.edit().putString("volume", SharedFolder.Volumes.INTERNAL).apply();
        show(words("Checking game files", "Pruefe Spieldateien", "Verification des jeux",
                   "Verificando archivos", "Verifica file"));
        new Thread(() -> {
            List<File> found = new ArrayList<>();
            List<String> ids = new ArrayList<>();
            String refusal = "", invalid = "";
            if (installed) {
                found.add(null); // The private import works after removing the original ROM.
                ids.add(prefs.getString(gameKey("region"), ""));
            }
            String[] names = SharedFolder.listForImport(folder);
            for (String name : GameImport.roms(names)) {
                File file = new File(folder, name);
                if (!file.isFile()) continue;
                String id = identify(file.getPath());
                if ("USA".equals(id) || "EUR".equals(id) || "JPN".equals(id)) {
                    if (installed && name.equals(prefs.getString(gameKey("name"), ""))
                            && id.equals(ids.get(0))) continue;
                    found.add(file);
                    ids.add(id);
                } else {
                    refusal = id;
                    invalid = name;
                }
            }
            final String last = refusal, fileName = invalid;
            app.runOnUiThread(() -> {
                if (app.isDestroyed() || app.isFinishing()) return;
                files.clear();
                regions.clear();
                files.addAll(found);
                regions.addAll(ids);
                selected = 0;
                folderUnavailable = names == null;
                invalidName = fileName;
                error = last;
                automatic = installed && !pauseAfterPicker && !folderUnavailable && app.isResumedForLauncher();
                pauseAfterPicker = false;
                menu();
                if (automatic) {
                    panels[0].postDelayed(play, 2000);
                    update = new UpdateDialog(false);
                    update.check();
                }
            });
        }, "launcher-scan").start();
    }

    private void copyGuide() {
        boolean card = !SharedFolder.Volumes.INTERNAL.equals(volumeId());
        String storage = card ? cardLabel() : locationName(volumeId());
        boolean enough = GameImport.hasRoom(card, app.getFilesDir().getUsableSpace(),
                card ? importRoot.getUsableSpace() : 0);
        guide = new String[] {
            words("Copy your decrypted ROM (.cci or .3ds) into the folder below. Use a file manager or transfer it from your PC over USB.",
                    "Kopiere deine entschluesselte ROM (.cci oder .3ds) per USB oder mit dem Dateimanager in den folgenden Ordner.",
                    "Copiez le fichier .cci ou .3ds dechiffre dans ce dossier par USB ou avec le gestionnaire de fichiers.",
                    "Copia el archivo .cci o .3ds descifrado en esta carpeta por USB o con el gestor de archivos.",
                    "Copia il file .cci o .3ds decifrato in questa cartella tramite USB o con il gestore file."),
            storage + " / " + SharedFolder.NAME + "/",
            words("When the copy is complete, return to Okarina. If your game is missing, press A to search again.",
                    "Kehre nach dem Kopieren zu Okarina zurueck. Falls dein Spiel fehlt, druecke A, um erneut zu suchen.",
                    "Une fois la copie terminee, revenez dans Okarina. Si le jeu manque, appuyez sur A pour le rechercher.",
                    "Cuando termine la copia, vuelve a Okarina. Si no aparece el juego, pulsa A para buscarlo.",
                    "Al termine della copia, torna a Okarina. Se il gioco non appare, premi A per cercarlo."),
            enough ? words("Supported versions", "Unterstuetzte Versionen", "Versions compatibles",
                    "Versiones compatibles", "Versioni supportate") + "  USA / EUR / JPN"
                : words("Low space. Press Y to check storage.", "Zu wenig Platz. Pruefe den Speicher mit Y.",
                        "Espace insuffisant. Y pour le stockage.", "Falta espacio. Pulsa Y para revisar.",
                        "Spazio insufficiente. Premi Y per verificare.")
        };
    }

    private final class UpdateDialog {
        final boolean manual;
        Release offer;
        boolean downloading, ready;

        UpdateDialog(boolean manual) {
            this.manual = manual;
        }

        boolean active() {
            return update == this && !app.isFinishing() && !app.isDestroyed();
        }

        void check() {
            if (manual) message("GitHub   /   " + words("Checking for updates...",
                    "Suche Updates...", "Verification...", "Buscando...", "Verifica..."));
            new Thread(() -> {
                try {
                    Release found = Updates.check(installedVersion);
                    app.runOnUiThread(() -> {
                        if (!active()) return;
                        if (found == null) {
                            if (manual) message(words("Up to date", "Aktuell",
                                    "A jour", "Al dia", "Aggiornato"));
                        } else if (manual || !found.tag.equals(prefs.getString("skipUpdate", ""))) {
                            offer = found;
                            if (manual) prompt();
                        }
                    });
                } catch (Exception e) {
                    android.util.Log.w("Okarina", "Update check failed", e);
                    app.runOnUiThread(() -> {
                        if (active() && manual) message(words("Cannot check for updates.",
                                "Suche fehlgeschlagen.", "Verification impossible.",
                                "No se pudo verificar.", "Verifica non riuscita."));
                    });
                }
            }, "release-check").start();
        }

        void message(String text) {
            reset();
            button(Input.B, "B  " + words("Back", "Zurueck", "Retour", "Volver", "Indietro"));
            show(text);
        }

        void prompt() {
            reset();
            button(Input.A, "A  " + words("Update now", "Jetzt aktualisieren", "Mettre a jour", "Actualizar", "Aggiorna"));
            button(Input.B, "B  " + words("Later", "Spaeter", "Plus tard", "Despues", "Dopo"));
            button(Input.X, "X  " + words("Skip version", "Version auslassen", "Ignorer la version",
                    "Saltar version", "Salta versione"));
            show(words("Update available", "Update verfuegbar", "Mise a jour disponible",
                    "Actualizacion disponible", "Aggiornamento disponibile") + "\n" + installedVersion + " -> "
                    + offer.tag + "   (" + ((offer.size + 999999) / 1000000) + " MB)\n\n" + offer.notes);
        }

        void key(int bit) {
            if (!buttons.contains(bit)) return;
            if (bit == Input.B || bit == Input.X) {
                if (bit == Input.X) prefs.edit().putString("skipUpdate", offer.tag).apply();
                menu();
                if (!manual && !downloading && app.isResumedForLauncher()) press(Input.A);
            } else if (bit == Input.A) {
                if (ready) install();
                else download();
            }
        }

        void download() {
            downloading = true;
            reset();
            String title = "GitHub   /   Okarina.apk   " + offer.tag + "\n\n";
            show(title + "0 %");
            new Thread(() -> {
                try {
                    Updates.download(app.getApplicationContext(), offer, percent ->
                            app.runOnUiThread(() -> {
                                if (active()) show(title + percent + " %");
                            }));
                    app.runOnUiThread(() -> {
                        if (!active()) return;
                        ready = true;
                        if (app.isResumedForLauncher()) install();
                        else installPrompt();
                    });
                } catch (Exception e) {
                    android.util.Log.w("Okarina", "Update rejected", e);
                    app.runOnUiThread(() -> {
                        if (active()) message(e instanceof SecurityException
                                ? words("Different APK signature.", "Andere APK-Signatur.", "Signature APK differente.",
                                        "Firma APK distinta.", "Firma APK diversa.")
                                : words("Download or check failed.", "Download oder Pruefung fehlgeschlagen.",
                                        "Echec du telechargement ou du controle.", "Error de descarga o verificacion.",
                                        "Download o verifica non riusciti."));
                    });
                }
            }, "release-download").start();
        }

        void installPrompt() {
            reset();
            button(Input.A, "A  " + words("Install", "Installieren", "Installer", "Instalar", "Installa"));
            button(Input.B, "B  " + words("Back", "Zurueck", "Retour", "Volver", "Indietro"));
            show("Okarina.apk   " + offer.tag + "\n\n" + words("Allow installation from Okarina in Android.",
                    "Installation durch Okarina in Android erlauben.", "Autorisez Okarina a installer des applis.",
                    "Permite instalar desde Okarina en Android.", "Consenti installazioni da Okarina in Android."));
        }

        void install() {
            try {
                if (!app.getPackageManager().canRequestPackageInstalls()) {
                    installPrompt();
                    app.startActivityForResult(new android.content.Intent(
                            android.provider.Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                            android.net.Uri.parse("package:" + app.getPackageName())), INSTALL_ACCESS);
                    return;
                }
                app.startActivity(UpdateProvider.install(app));
                menu();
            } catch (RuntimeException e) {
                android.util.Log.w("Okarina", "Cannot start installer", e);
                message(words("Cannot open installer.", "Installation nicht verfuegbar.",
                        "Installation impossible.", "No se puede instalar.", "Installazione non disponibile."));
            }
        }
    }

    static final int INSTALL_ACCESS = 701;
    private UpdateDialog update;

    void installAccessResult() {
        if (update != null && update.ready && app.getPackageManager().canRequestPackageInstalls())
            update.install();
    }

    private void automaticStart() {
        if (!automatic) return;
        stopTimer();
        if (update != null && update.offer != null) update.prompt();
        else {
            update = null;
            press(Input.A);
        }
    }

    private void menu() {
        update = null;
        reset();
        String title;
        if (folderUnavailable || files.isEmpty()) {
            String location = locationName(volumeId()) + " / " + SharedFolder.NAME;
            if (folderUnavailable) {
                title = location + "\n\n" + words(
                        "Cannot open folder. Check file access.",
                        "Ordner nicht verfuegbar. Pruefe den Dateizugriff.",
                        "Dossier inaccessible. Verifiez les autorisations.",
                        "Carpeta inaccesible. Revisa los permisos.",
                        "Cartella inaccessibile. Verifica i permessi.");
            } else if (error.isEmpty()) {
                copyGuide();
                title = "";
            } else {
                title = invalidName + "\n" + issue(error) + "\n\n" + location
                        + "\n.cci / .3ds   USA / EUR / JPN";
            }
            waitingForRom = files.isEmpty();
            search();
        } else {
            File rom = files.get(selected);
            String name = rom == null ? prefs.getString(gameKey("name"), "") : rom.getName();
            // Put the volume and instructions before the variable-length file name.
            title = "Ocarina of Time 3D  /  " + regions.get(selected) + "\n" + locationName(volumeId());
            if (rom != null) {
                title += "\n\n" + words("First launch may take a few minutes.",
                        "Der erste Start kann Minuten dauern.",
                        "Premier lancement en quelques min.",
                        "El primer inicio tarda unos minutos.",
                        "Il primo avvio dura alcuni minuti.")
                        + "\n" + words("Keep a backup of your ROM.", "Bewahre eine Kopie der ROM auf.",
                                "Gardez une copie de la ROM.", "Guarda una copia de la ROM.",
                                "Conserva una copia della ROM.");
            } else if (automatic) {
                title += "\n\n" + words("Starting automatically...", "Automatischer Start...",
                        "Demarrage automatique...", "Inicio automatico...", "Avvio automatico...");
            }
            title += "\n\n" + name;
            button(Input.A, "A  " + (rom == null ? words("Play", "Spielen", "Jouer", "Jugar", "Gioca")
                    : words("Install & Play", "Installieren + Spielen", "Installer et jouer",
                            "Instalar y jugar", "Installa e gioca")));
            accept = () -> app.launchChoice(rom);
            if (files.size() > 1)
                button(Input.R, "L/R  " + words("Game", "Spiel", "Jeu", "Juego", "Gioco")
                        + "  " + (selected + 1) + "/" + files.size());
        }
        button(Input.Y, "Y  " + (guide == null ? storageLabel()
                : words("Change storage", "Speicherort wechseln", "Changer le stockage",
                        "Cambiar memoria", "Cambia memoria")));
        languageAndExit();
        if (automatic) button(Input.SELECT, "SELECT  " + words("Pause", "Pause", "Pause", "Pausa", "Pausa"));
        else button(Input.START, "START  " + words("Check for updates", "Updates suchen",
                "Mises a jour", "Buscar actualizaciones", "Cerca aggiornamenti"));
        show(title);
    }

    boolean waitingForRom() { return waitingForRom; }

    private void search() {
        button(Input.A, "A  " + words("Search again", "Erneut suchen", "Rechercher", "Buscar", "Cerca"));
        accept = app::scanAgain;
    }

    boolean key(KeyEvent event) {
        int bit = Input.bit(event.getKeyCode());
        if (bit == 0) return false;
        if (event.isCanceled()) {
            heldKeys &= ~bit;
        } else if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
            // Check before pausing so a hidden START cannot open the updater.
            // L/R share a row. B also keeps the original after installation.
            boolean available = buttons.contains(bit) || (bit == Input.L && buttons.contains(Input.R))
                    || (bit == Input.B && original != null);
            pauseCountdown();
            if (available && bit != Input.SELECT) heldKeys |= bit;
        } else if (event.getAction() == KeyEvent.ACTION_UP && (heldKeys & bit) != 0) {
            heldKeys &= ~bit;
            press(bit);
        }
        return true;
    }

    private void press(int bit) {
        stopTimer();
        if (update != null) {
            update.key(bit);
            return;
        }
        if (bit == Input.START && buttons.contains(Input.START)) {
            update = new UpdateDialog(true);
            update.check();
            return;
        }
        if (original != null) {
            if (bit == Input.A || bit == Input.B) accept.run();
            else if (bit == Input.X) afterInstall(original, !confirmingDelete);
            else if (bit == Input.Y && confirmingDelete) {
                verifyOriginal(original);
            }
            return;
        }
        if (bit == Input.Y && buttons.contains(Input.Y)) {
            app.chooseStorage();
            return;
        }
        if (locations != null && (bit == Input.L || bit == Input.R)) {
            locationIndex = Math.floorMod(locationIndex + (bit == Input.L ? -1 : 1), locations.length);
        } else if (bit == Input.L && buttons.contains(Input.R)) {
            selected = (selected + files.size() - 1) % files.size();
        } else if (!buttons.contains(bit)) {
            return;
        } else if (bit == Input.A) {
            accept.run();
            return;
        } else if (bit == Input.B) {
            if (locations != null && java.util.Arrays.asList(locations).contains(volumeId())) {
                pauseAfterPicker = true;
                app.scanAgain();
            } else if (accept == null) app.cancelImport();
            else app.finish();
            return;
        } else if (bit == Input.R) {
            selected = (selected + 1) % files.size();
        } else if (bit == Input.X) {
            language = (language + 1) % 5;
            prefs.edit().putInt("language", language).apply();
        }
        if (locations != null) locationMenu();
        else menu();
    }

    void imported(File rom) {
        prefs.edit().putString(gameKey("name"), rom.getName()).putString(gameKey("region"), regions.get(selected)).apply();
    }

    void afterInstall(GameStore.Original source, boolean confirm) {
        reset();
        original = source;
        confirmingDelete = confirm;
        accept = () -> app.launchChoice(null);
        button(Input.A, "A  " + words("Keep and play", "Behalten + Spielen", "Garder et jouer",
                "Conservar y jugar", "Conserva e gioca"));
        String title;
        if (confirm) {
            // A second tap on the same row backs out. Deleting takes a
            // different button and a different touch target.
            button(Input.X, "X  " + words("Back", "Zurueck", "Retour", "Volver", "Indietro"));
            button(Input.Y, "Y  " + words("Delete and play", "Loeschen + Spielen",
                    "Supprimer et jouer", "Borrar y jugar", "Elimina e gioca"));
            title = words("Permanently delete the original ROM?",
                    "Original-ROM endgueltig loeschen?", "Supprimer la ROM definitivement ?",
                    "Borrar la ROM para siempre ?", "Eliminare la ROM per sempre ?")
                    + "\n" + words("Keep a backup for reinstalling.", "Kopie zur Neuinstallation behalten.",
                            "Gardez une copie pour reinstaller.", "Guarda una copia para reinstalar.",
                            "Conserva una copia per reinstallare.");
        } else {
            button(Input.X, "X  " + words("Delete ROM...", "ROM loeschen...", "Supprimer la ROM...",
                    "Borrar ROM...", "Elimina ROM..."));
            title = words("Game installed", "Spiel installiert", "Jeu installe", "Juego instalado",
                    "Gioco installato") + "\n" + words("Original ROM", "Original-ROM", "ROM originale",
                            "ROM original", "ROM originale");
        }
        show(title + "\n\n" + locationName(volumeId()) + " / " + SharedFolder.NAME
                + "\n" + source.file.getName() + "\n" + source.size() / 1000000 + " MB");
    }

    private void verifyOriginal(GameStore.Original source) {
        reset();
        actions = words("Please wait", "Bitte warten", "Veuillez patienter", "Espera un momento", "Attendi");
        show(words("Checking original ROM", "Pruefe Original-ROM", "Verification de la ROM originale",
                "Verificando ROM original", "Verifica ROM originale"));
        verification = new Thread(() -> {
            boolean removed = app.removeOriginal(source);
            app.runOnUiThread(() -> {
                verification = null;
                if (app.isDestroyed() || app.isFinishing()) return;
                if (removed) app.launchChoice(null);
                else removalFailed();
            });
        }, "verify-original");
        verification.start();
    }

    private void removalFailed() {
        reset();
        button(Input.A, "A  " + words("Continue", "Weiter", "Continuer", "Continuar", "Continua"));
        accept = () -> app.launchChoice(null);
        show(words("ROM not deleted. Check file and storage.",
                "ROM nicht geloescht. Pruefe Datei und Speicher.",
                "ROM non supprimee. Verifiez fichier et stockage.",
                "ROM no borrada. Revisa archivo y almacenamiento.",
                "ROM non eliminata. Controlla file e memoria."));
    }

    private String issue(String kind) {
        switch (kind) {
            case "foreign": return words("Another game", "Anderes Spiel", "Autre jeu", "Otro juego", "Altro gioco");
            case "revision": return words("Unsupported revision", "Unbekannte Spielversion",
                    "Version incompatible", "Version incompatible", "Versione non supportata");
            case "encrypted": return words("Encrypted file", "Datei verschluesselt",
                    "Fichier chiffre", "Archivo cifrado", "File cifrato");
            case "stopped": return words("Cancelled", "Abgebrochen", "Annule", "Cancelado", "Annullato");
            case "write": return words("Cannot save the game. Check available storage.",
                    "Speichern fehlgeschlagen. Pruefe den freien Speicher.",
                    "Ecriture impossible. Verifiez l'espace libre.",
                    "No se puede guardar. Comprueba el espacio libre.",
                    "Scrittura non riuscita. Controlla lo spazio libero.");
            default: return words("Check the game file and copy it again.",
                    "Pruefe die Spieldatei und kopiere sie erneut.",
                    "Verifiez le fichier et recopiez-le.", "Revisa el archivo y vuelve a copiarlo.",
                    "Controlla il file e copialo di nuovo.");
        }
    }

    void refusal(String kind, File root) {
        reset();
        search();
        button(Input.B, "B  " + words("Back", "Zurueck", "Retour", "Volver", "Indietro"));
        String message = issue(kind);
        if ("write".equals(kind)) {
            message += "\n\n" + selectedSpace(root);
            button(Input.Y, "Y  " + storageLabel());
        }
        show(message);
    }

    void progress(int percent) {
        // The last progress callback counts verified bytes. File sync,
        // executable creation and publication still have to complete.
        if (percent >= 100) {
            reset();
            String dots = "...".substring(0, 1 + (int)(SystemClock.uptimeMillis() / 400 % 3));
            actions = words("Please wait", "Bitte warten", "Veuillez patienter",
                    "Espera un momento", "Attendi") + dots;
            show(words("Finishing installation", "Installation wird abgeschlossen",
                    "Fin de l'installation", "Finalizando la instalacion", "Completamento installazione")
                    + dots + "\n\n" + locationName(volumeId()));
            return;
        }
        // Keep a pending Cancel gesture across percentage updates.
        if (!showingProgress) {
            reset();
            showingProgress = true;
            button(Input.B, "B  " + words("Cancel", "Abbrechen", "Annuler", "Cancelar", "Annulla"));
        }
        int n = Math.min(20, percent / 5);
        show(words("Checking game", "Pruefe Spiel", "Verification du jeu", "Verificando juego",
                "Verifica gioco") + "\n\n[" + "####################".substring(0, n)
                + "--------------------".substring(n) + "] " + percent + "%");
    }

    void graphics(boolean dds, int stage, int current, int count) {
        if (phase < 0) {
            opened = SystemClock.uptimeMillis();
            reset();
            panels[1].show((dds ? "RG DDS" : "RG DS") + "   /   " + installedVersion);
        }
        phase = stage;
        done = current;
        total = count;
        panels[0].show("");
    }

    void finishGraphics(Runnable next) {
        if (phase < 0) { next.run(); return; }
        finished = SystemClock.uptimeMillis();
        done = total = Math.max(1, total);
        panels[0].invalidate();
        panels[0].postDelayed(() -> {
            if (app.isDestroyed() || app.isFinishing()) return;
            hide();
            next.run();
        }, flashDuration());
    }
}
