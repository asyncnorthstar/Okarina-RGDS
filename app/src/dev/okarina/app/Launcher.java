// Okarina.apk. Both panels overlay the existing SurfaceViews, so the player
// keeps its surfaces while the import and graphics preparation are visible.
package dev.okarina.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.attribute.BasicFileAttributes;
import java.time.Instant;
import java.time.ZoneId;
import java.time.format.DateTimeFormatter;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.function.IntConsumer;

final class Launcher {
    private static final List<String> LANGUAGES = java.util.Arrays.asList("en", "de", "fr", "es", "it");
    private static final long MIB = 1024 * 1024;

    static native int[] displaySettings(String path, boolean dds);
    private static native int flashDuration();
    private static native String identify(String path);
    private static native void paint(Bitmap target, boolean top, String label, String[] guide,
                                     String[] home, int language, boolean card, boolean autostart,
                                     int paused, int percent, int cursor, boolean gameCheck, boolean installing,
                                     int phase, int done, int total, long elapsed, int finish, int[] rows,
                                     String picture, boolean options);

    private final Main app;
    private final SharedPreferences prefs;
    private final String installedVersion;
    private final Panel[] panels = new Panel[2];
    private final List<File> files = new ArrayList<>();
    private final List<String> regions = new ArrayList<>();
    private final List<Runnable> items = new ArrayList<>();
    private final HashMap<Integer, Runnable> previous = new HashMap<>();
    private GameStore.Title installed, incomplete;
    private File repairSource;
    private String repairRegion;
    private int language, selected, cursor;
    private String model, error = "", invalidName = "", actions = "";
    private boolean automatic, folderUnavailable, waitingForRom;
    private boolean card, autostart, options;
    private int homeCursor, optionCursor, firstSetting;
    private long lastSave, usableBytes;
    private StateHint stateHint;
    private File states;
    private String picture, thumbnail;
    private int thumbnailRow;
    private File importRoot;
    private String[] guide, home;
    private SharedFolder.Volumes volumes;
    private String[] locations;
    private int locationIndex;
    private boolean pauseNextScan, reopenOptions;
    private Runnable pendingDocument;
    private Runnable back;
    private Thread verification;
    private int importPercent = -1;
    private boolean checkingGame;
    private enum ImportStep { GAME, INSTALL }
    private ImportStep importStep;
    // A gesture belongs to the row and screen where it began.
    private int heldKey, touchedRow = -1, hat;
    private boolean touchedLeft;
    private int repeatBit;
    private long repeatSince;
    private final Runnable repeat = new Runnable() {
        @Override public void run() {
            if (repeatBit == 0) return;
            move(repeatBit);
            panels[1].postDelayed(this, SystemClock.uptimeMillis() - repeatSince < 1500 ? 90 : 55);
        }
    };
    private int phase = -1, done, total;
    private long opened = SystemClock.uptimeMillis(), pausedAt, finished = -1;
    private final Runnable play = this::automaticStart;

    Launcher(Main app) {
        this.app = app;
        try {
            installedVersion = "v" + app.getPackageManager().getPackageInfo(app.getPackageName(), 0).versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            throw new AssertionError(e);
        }
        prefs = app.getSharedPreferences("launcher", Context.MODE_PRIVATE);
        autostart = prefs.getBoolean("autostart", false);
        int saved = prefs.getInt("language", menuLanguage(null));
        language = saved >= 0 && saved < LANGUAGES.size() ? saved : 0;
    }

    // APKs without a launcher follow the device language.
    static int menuLanguage(Launcher launcher) {
        if (launcher != null) return launcher.language;
        return Math.max(0, LANGUAGES.indexOf(Locale.getDefault().getLanguage()));
    }

    private String words(String... choices) { return choices[language]; }

    String panelPicture(boolean top) {
        if (top) return picture;
        return cursor == thumbnailRow ? thumbnail : null;
    }

    private final class Panel extends View {
        final boolean top;
        Bitmap frame;
        String label = "";
        // First row's Y, pitch and text X in bitmap pixels, then native selection and animation state.
        final int[] rows = new int[7];

        Panel(Context context, boolean top) {
            super(context);
            this.top = top;
            setVisibility(GONE);
            setClickable(true);
            // On RG DS, Android consumed the first D-pad key after a tap to focus this view.
            setFocusable(false);
        }

        @Override protected void onDraw(Canvas canvas) {
            if (frame == null || frame.getWidth() != getWidth() || frame.getHeight() != getHeight()) {
                frame = Bitmap.createBitmap(getWidth(), getHeight(), Bitmap.Config.ARGB_8888);
                rows[1] = 0;
                // The two displays can have different densities. Coordinates
                // for both drawing and touch are already in physical pixels.
                frame.setDensity(Bitmap.DENSITY_NONE);
            }
            long now = SystemClock.uptimeMillis();
            int paused = automatic ? -1 : (int) Math.min(Integer.MAX_VALUE, now - pausedAt);
            int row = items.isEmpty() ? -1 : cursor;
            boolean waiting = top && checkingGame && importPercent < 0;
            String text = waiting ? label + "...".substring(0, 1 + (int)(now / 400 % 3)) : label;
            paint(frame, top, text, top ? guide : null, home, language, card, autostart, paused,
                    importPercent, row, importStep == ImportStep.GAME, importStep == ImportStep.INSTALL,
                    phase, done, total, now - opened,
                    finished < 0 ? -1 : (int)(now - finished), rows, panelPicture(top), options);
            canvas.drawBitmap(frame, 0, 0, null);
            if (importStep != null || phase >= 0) postInvalidateDelayed(40);
            else if (waiting) postInvalidateDelayed(400);
            else if (!app.isFinishing() && top && options) postInvalidateDelayed(1000);
            else if (!app.isFinishing() && (top ? home != null : row >= 0))
                postInvalidateDelayed(Math.max(1, 33 - (SystemClock.uptimeMillis() - now)));
        }

        @Override public void onWindowFocusChanged(boolean focused) {
            super.onWindowFocusChanged(focused);
            if (!focused) {
                hat = 0;
                cancelGestures();
            }
        }

        @Override public boolean onTouchEvent(MotionEvent event) {
            if (top || rows[1] <= 0 || phase >= 0) return true;
            int y = (int) event.getY() - rows[0];
            int index = event.getX() < 0 || event.getX() >= getWidth() || y < 0 || event.getY() >= getHeight()
                    ? -1 : y / rows[1];
            // The left half of the Options value changes it backwards.
            float right = (getWidth() - event.getX()) * 768 / getHeight();
            boolean left = options && previous.containsKey(index) && right <= 306 && right > 169;
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    cancelGestures();
                    pauseCountdown();
                    if (index >= 0 && index < items.size()) {
                        cursor = touchedRow = index;
                        touchedLeft = left;
                        invalidate();
                    }
                    break;
                case MotionEvent.ACTION_MOVE:
                    if (index != touchedRow || left != touchedLeft) touchedRow = -1;
                    break;
                case MotionEvent.ACTION_UP:
                    if (index >= 0 && index == touchedRow && left == touchedLeft)
                        activate(left ? previous.get(index) : items.get(index));
                    touchedRow = -1;
                    break;
                case MotionEvent.ACTION_POINTER_DOWN:
                case MotionEvent.ACTION_CANCEL:
                    touchedRow = -1;
                    break;
            }
            return true;
        }

        void show(String text) {
            // A rescan can replace the preview without changing the displayed minute.
            if (!label.equals(text) || (!top && thumbnail != null)) {
                rows[1] = 0; // Wait for this screen's layout before accepting a tap.
                rows[3] = -1;
            }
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
        hat = 0;
        cancelGestures();
        pauseCountdown();
    }

    private void pauseCountdown() {
        if (automatic) {
            stopTimer();
            update = null;
            pausedAt = SystemClock.uptimeMillis();
            panels[1].invalidate();
        }
    }

    private void cancelGestures() {
        heldKey = 0;
        touchedRow = -1;
        if (repeatBit != 0) {
            repeatBit = 0;
            panels[1].removeCallbacks(repeat);
        }
    }

    void hide() {
        update = null;
        hat = 0;
        reset();
        locations = null;
        volumes = null;
        stopTimer();
        for (Panel p : panels) {
            p.setVisibility(View.GONE);
            p.frame = null;
            p.rows[1] = 0;
        }
        phase = -1;
        finished = -1;
    }

    private void item(String caption, Runnable action) {
        items.add(action);
        actions += (actions.isEmpty() ? "" : "\n") + caption;
    }

    // The shared renderer marks the second action in a confirmation with two tabs.
    private void confirm(String caption, Runnable action) {
        item("\t\t" + caption, action);
    }

    private void backItem(Runnable action) {
        back = action;
        item((options ? "\t" : "") + words("Back", "Zurück", "Retour", "Volver", "Indietro"), action);
    }

    // Refresh the installed game and saves without starting a countdown.
    void scanPaused() {
        pauseNextScan = true;
        app.scanAgain();
    }

    // Keep the row selected so A can cycle through the available values.
    private void cycle(String caption, IntConsumer change) {
        int row = items.size();
        IntConsumer select = step -> {
            change.accept(step);
            if (locations != null) locationMenu();
            else menu();
            cursor = row;
        };
        previous.put(row, () -> select.accept(-1));
        item(caption, () -> select.accept(1));
    }

    private void reset() {
        cancelGestures();
        importPercent = -1;
        checkingGame = false;
        importStep = null;
        guide = home = null;
        picture = thumbnail = null;
        waitingForRom = false;
        options = false;
        actions = "";
        items.clear();
        previous.clear();
        back = null;
        cursor = 0;
    }

    private void show(String message) {
        panels[0].show("OKARINA " + installedVersion + "   /   " + model + (guide == null ? "\n\n" + message : ""));
        panels[1].show(actions);
    }

    void storage(boolean dds, Runnable request) {
        model = dds ? "RG DDS" : "RG DS";
        reset();
        item(words("Allow access", "Zugriff erlauben", "Autoriser", "Permitir", "Consenti"), request);
        backItem(app::finish);
        show("Okarina-RGDS/\n\n" + words(
                "Allow All files access for your game and saves, then return to Okarina.",
                "Erlaube den Zugriff auf alle Dateien für Spiel und Spielstände. Kehre dann zu Okarina zurück.",
                "Autorisez l'accès à tous les fichiers pour le jeu et les sauvegardes, puis revenez ici.",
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
        pendingDocument = null;
        model = dds ? "RG DDS" : "RG DS";
        reset();
        search();
        item(storageLabel(), app::chooseStorage);
        backItem(app::finish);
        card = !SharedFolder.Volumes.INTERNAL.equals(volumeId());
        show(locationName(volumeId()) + "\n" + storageAdvice() + "\n\n" + reason);
    }

    void locations(SharedFolder.Volumes available, boolean dds) {
        pendingDocument = null;
        stopTimer();
        model = dds ? "RG DDS" : "RG DS";
        volumes = available;
        locations = volumes.ids();
        locationIndex = Math.max(0, java.util.Arrays.asList(locations).indexOf(volumeId()));
        locationMenu();
    }

    private String freeSpace(long bytes) {
        long mib = bytes / MIB;
        String amount = mib < 1024 ? mib + " MiB"
                : mib / 1024 + (language == 0 ? "." : ",") + mib % 1024 * 10 / 1024 + " GiB";
        return amount + " " + words("free", "frei", "libres", "libres", "liberi");
    }

    private static String sizeMiB(long bytes) {
        return (bytes > 0 ? (bytes - 1) / MIB + 1 : 0) + " MiB";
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
                "Installation (hors ROM)", "Instalación (sin ROM)", "Installazione (senza ROM)")
                + "\n" + (onCard ? sizeMiB(GameImport.CARD_BYTES) + " SD + " : "")
                + sizeMiB(GameImport.internalBytes(onCard)) + " "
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
        String title = words("ROM, game data and saves", "ROM, Spieldaten und Spielstände", "ROM, jeu et sauvegardes",
                "ROM, juego y partidas", "ROM, gioco e salvataggi") + "\n"
                + spaceSummary(id, card, card == null ? null : volumes.resolve(card), true);
        if (saved != null && !java.util.Arrays.asList(locations).contains(saved)) {
            title = locationName(saved) + " " + words("unavailable", "nicht verfügbar",
                    "indisponible", "no disponible", "non disponibile") + "\n"
                    + words("Insert it and select Refresh.", "Einlegen und Aktualisieren wählen.",
                            "Insérez-la et sélectionnez Actualiser.", "Insértala y elige Actualizar.",
                            "Inseriscila e seleziona Aggiorna.") + "\n" + title;
        } else if (locations.length == 1) {
            title += "\n" + words("No writable SD card", "Keine beschreibbare SD-Karte",
                    "Aucune carte SD accessible", "Sin tarjeta SD disponible", "Scheda SD non disponibile");
        } else {
            title += "\n" + words("Files stay where they are.", "Dateien werden nicht verschoben.",
                    "Les fichiers restent en place.", "Los archivos no se mueven.",
                    "I file non vengono spostati.");
        }
        // Each action must fit a single row for touch hit testing.
        item(words("Confirm", "Bestätigen", "Confirmer", "Confirmar", "Conferma"), () -> {
            prefs.edit().putString("volume", id).apply();
            scanPaused();
        });
        if (locations.length > 1)
            cycle(storageLabel(), step -> locationIndex = Math.floorMod(locationIndex + step, locations.length));
        item(words("Refresh", "Aktualisieren", "Actualiser", "Actualizar", "Aggiorna"), app::chooseStorage);
        languageItem();
        backItem(() -> {
            if (java.util.Arrays.asList(locations).contains(saved)) {
                // Recheck the volume before returning to its game list.
                reopenOptions = installed != null;
                scanPaused();
            } else app.finish();
        });
        show(title);
    }

    private String storageLabel() {
        return words("Storage", "Speicherort", "Stockage", "Almacenamiento", "Memoria");
    }

    private void languageItem() {
        String name = words("English", "Deutsch", "Français", "Español", "Italiano");
        cycle(words("Language", "Sprache", "Langue", "Idioma", "Lingua") + "  " + name, step -> {
            language = Math.floorMod(language + step, LANGUAGES.size());
            prefs.edit().putInt("language", language).apply();
        });
    }

    boolean visible() {
        return panels[0] != null && panels[0].getVisibility() == View.VISIBLE;
    }

    // Read only slot metadata on the scan worker. System files and state
    // snapshots can be newer than the last in-game save.
    private static long lastSave(File folder) {
        File saves = new File(folder, "saves");
        File data = new File(saves, "savedata");
        long latest = 0;
        try {
            if (Files.isSymbolicLink(saves.toPath()) || Files.isSymbolicLink(data.toPath())) return 0;
            String[] names = data.list();
            if (names == null) return 0;
            for (String name : names) {
                if (!name.matches("save[0-9]{2}\\.bin")) continue;
                try {
                    BasicFileAttributes file = Files.readAttributes(new File(data, name).toPath(),
                            BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS);
                    if (file.isRegularFile() && file.size() > 0)
                        latest = Math.max(latest, file.lastModifiedTime().toMillis());
                } catch (IOException ignored) {
                    // A disappearing slot must not hide another slot's timestamp.
                }
            }
        } catch (SecurityException unavailable) {
            return 0;
        }
        return latest;
    }

    private String dateTime(Instant saved) {
        String date = words("yyyy-MM-dd", "dd.MM.yyyy", "dd/MM/yyyy", "dd/MM/yyyy", "dd/MM/yyyy");
        return DateTimeFormatter.ofPattern(date + " HH:mm", Locale.ROOT)
                .withZone(ZoneId.systemDefault()).format(saved);
    }

    void open(File folder, GameStore current, boolean playable, boolean dds) {
        open(folder, current, playable, dds, null);
    }

    void open(File folder, GameStore current, boolean playable, boolean dds, String failure) {
        model = dds ? "RG DDS" : "RG DS";
        stopTimer();
        reset();
        importRoot = folder.getParentFile();
        if (volumeId() == null)
            prefs.edit().putString("volume", SharedFolder.Volumes.INTERNAL).apply();
        card = !SharedFolder.Volumes.INTERNAL.equals(volumeId());
        boolean recovering = current != null && current.pendingImport();
        checkingGame = recovering;
        show(recovering ? words("Checking the previous installation", "Prüfe die bisherige Installation",
                "Vérification de l'installation précédente", "Verificando la instalación anterior",
                "Verifica installazione precedente")
                : words("Checking game files", "Prüfe Spieldateien", "Vérification des jeux",
                        "Verificando archivos", "Verifica file"));
        new Thread(() -> {
            List<File> found = new ArrayList<>();
            List<String> ids = new ArrayList<>();
            String refusal = "", invalid = "";
            // Older versions kept the description in per-volume preferences.
            GameStore.Title existing = current == null ? null : current.title(new GameStore.Title(
                    prefs.getString(gameKey("name"), "?"), prefs.getString(gameKey("region"), "?")));
            Check recovery = recovering ? verifyPrevious(current, existing.region) : null;
            boolean usable = recovering ? recovery == Check.OK : playable;
            GameStore.Title title = usable ? existing : null;
            File candidate = null;
            String candidateRegion = null;
            if (title != null) {
                found.add(null); // The private import works after removing the original ROM.
                ids.add(title.region);
            }
            String[] names = SharedFolder.listForImport(folder);
            for (String name : GameImport.roms(names)) {
                File file = new File(folder, name);
                if (!file.isFile()) continue;
                String id = identify(file.getPath());
                if (supported(id)) {
                    if ((existing == null || !supported(existing.region) || id.equals(existing.region))
                            && (candidate == null || existing != null && name.equals(existing.name))) {
                        candidate = file;
                        candidateRegion = id;
                    }
                    if (title != null && name.equals(title.name) && id.equals(title.region)) continue;
                    found.add(file);
                    ids.add(id);
                } else {
                    refusal = id;
                    invalid = name;
                }
            }
            final File source = candidate;
            final String sourceRegion = candidateRegion;
            final String last = refusal, fileName = invalid;
            final long saved = title == null ? 0 : lastSave(folder);
            final File slots = new File(folder, "states");
            final StateHint hint = title == null ? null : newestState(slots);
            final long available = title == null ? 0 : folder.getUsableSpace();
            app.runOnUiThread(() -> {
                if (app.isDestroyed() || app.isFinishing()) return;
                files.clear();
                regions.clear();
                files.addAll(found);
                regions.addAll(ids);
                installed = title;
                incomplete = title == null ? existing : null;
                repairSource = source;
                repairRegion = sourceRegion;
                lastSave = saved;
                stateHint = hint;
                states = hint != null ? slots : null;
                usableBytes = available;
                selected = 0;
                if (!reopenOptions) homeCursor = optionCursor = 0;
                folderUnavailable = names == null;
                invalidName = fileName;
                error = last;
                automatic = !recovering && autostart && installed != null && !pauseNextScan && !folderUnavailable
                        && app.isResumedForLauncher();
                pauseNextScan = false;
                if (recovering) {
                    pendingDocument = null;
                    reopenOptions = false;
                    if (recovery == Check.OK) refusal(failure == null ? "interrupted" : failure, importRoot, true);
                    else checkResult(recovery);
                    return;
                }
                if (pendingDocument != null) {
                    Runnable result = pendingDocument;
                    pendingDocument = null;
                    result.run();
                    return;
                }
                if (installed != null && !folderUnavailable && !reopenOptions) showHome();
                else menu();
                reopenOptions = false;
                if (automatic) {
                    panels[0].postDelayed(play, 2000);
                    update = new UpdateDialog(false);
                    update.check();
                }
            });
        }, "launcher-scan").start();
    }

    private Check verifyPrevious(GameStore store, String region) {
        try {
            store.discardStaging();
            Check result = app.checkInstallation(region, ignored -> {});
            if (result == Check.OK) store.finishRecovery();
            return result;
        } catch (IOException | SecurityException e) {
            return Check.STORAGE;
        }
    }

    private void copyGuide() {
        boolean card = !SharedFolder.Volumes.INTERNAL.equals(volumeId());
        String storage = card ? cardLabel() : locationName(volumeId());
        boolean enough = GameImport.hasRoom(card, app.getFilesDir().getUsableSpace(),
                card ? importRoot.getUsableSpace() : 0);
        guide = new String[] {
            words("Use Choose ROM to open your decrypted .cci or .3ds file. Or copy it by USB to this folder.",
                    "Öffne die entschlüsselte .cci oder .3ds mit ROM auswählen oder kopiere sie per USB in diesen Ordner.",
                    "Ouvrez le fichier .cci ou .3ds déchiffré avec Choisir une ROM ou copiez-le par USB dans ce dossier.",
                    "Usa Elegir ROM para abrir el archivo .cci o .3ds descifrado o cópialo por USB en esta carpeta.",
                    "Apri il file .cci o .3ds decrittato con Scegli ROM o copialo tramite USB in questa cartella."),
            storage + " / " + SharedFolder.NAME + "/",
            words("After copying, return to Okarina. If your game is missing, select Search again.",
                    "Kehre nach dem Kopieren zu Okarina zurück. Falls dein Spiel fehlt, wähle Erneut suchen.",
                    "Après la copie, revenez dans Okarina. Si le jeu manque, choisissez Rechercher.",
                    "Cuando termine la copia, vuelve a Okarina. Si no aparece el juego, elige Buscar.",
                    "Al termine della copia, torna a Okarina. Se il gioco non appare, seleziona Cerca."),
            enough ? words("Supported versions", "Unterstützte Versionen", "Versions compatibles",
                    "Versiones compatibles", "Versioni supportate") + "  USA / EUR / JPN"
                : words("Low space. Check storage.", "Zu wenig Platz. Prüfe den Speicherort.",
                        "Espace insuffisant. Vérifiez le stockage.", "Falta espacio. Revisa la memoria.",
                        "Spazio insufficiente. Verifica la memoria.")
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
                    "Suche Updates...", "Vérification...", "Buscando...", "Verifica..."));
            new Thread(() -> {
                try {
                    Release found = Updates.check(installedVersion);
                    app.runOnUiThread(() -> {
                        if (!active()) return;
                        if (found == null) {
                            if (manual) message(words("Up to date", "Aktuell",
                                    "À jour", "Al día", "Aggiornato"));
                        } else if (manual || !found.tag.equals(prefs.getString("skipUpdate", ""))) {
                            offer = found;
                            if (manual) prompt();
                        }
                    });
                } catch (Exception e) {
                    android.util.Log.w("Okarina", "Update check failed", e);
                    app.runOnUiThread(() -> {
                        if (active() && manual) message(words("Cannot check for updates.",
                                "Suche fehlgeschlagen.", "Vérification impossible.",
                                "No se pudo verificar.", "Verifica non riuscita."));
                    });
                }
            }, "release-check").start();
        }

        void message(String text) {
            reset();
            backItem(this::dismiss);
            show(text);
        }

        void prompt() {
            reset();
            // Only the explicit Later and Skip actions continue automatic start.
            back = manual ? Launcher.this::menu : Launcher.this::showHome;
            item(words("Update now", "Jetzt aktualisieren", "Mettre à jour", "Actualizar", "Aggiorna"), this::download);
            item(words("Later", "Später", "Plus tard", "Después", "Dopo"), this::dismiss);
            item(words("Skip version", "Version auslassen", "Ignorer la version",
                    "Saltar versión", "Salta versione"), () -> {
                prefs.edit().putString("skipUpdate", offer.tag).apply();
                dismiss();
            });
            show(words("Update available", "Update verfügbar", "Mise à jour disponible",
                    "Actualización disponible", "Aggiornamento disponibile") + "\n" + installedVersion + " -> "
                    + offer.tag + "   (" + sizeMiB(offer.size) + ")\n\n" + offer.notes);
        }

        void dismiss() {
            if (manual) menu();
            else {
                showHome();
                if (!downloading && app.isResumedForLauncher()) app.launchChoice(null);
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
                                ? words("Different APK signature.", "Andere APK-Signatur.", "Signature APK différente.",
                                        "Firma APK distinta.", "Firma APK diversa.")
                                : words("Download or check failed.", "Download oder Prüfung fehlgeschlagen.",
                                        "Échec du téléchargement ou du contrôle.", "Error de descarga o verificación.",
                                        "Download o verifica non riusciti."));
                    });
                }
            }, "release-download").start();
        }

        void installPrompt() {
            reset();
            item(words("Install", "Installieren", "Installer", "Instalar", "Installa"), this::install);
            backItem(this::dismiss);
            show("Okarina.apk   " + offer.tag + "\n\n" + words("Allow installation from Okarina in Android.",
                    "Installation durch Okarina in Android erlauben.", "Autorisez Okarina à installer des applis.",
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
                if (manual) menu();
                else showHome();
            } catch (RuntimeException e) {
                android.util.Log.w("Okarina", "Cannot start installer", e);
                message(words("Cannot open installer.", "Installation nicht verfügbar.",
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
            app.launchChoice(null);
        }
    }

    private String playLabel() {
        return words("Play", "Spielen", "Jouer", "Jugar", "Gioca");
    }

    // The scan reads metadata only. The lower panel loads the picture on
    // focus. Continue checks compatibility and pins the pair of state files.
    private static final class StateHint {
        String name;
        java.nio.file.attribute.FileTime saved;
    }

    private static StateHint newestState(File dir) {
        StateHint hint = null;
        try {
            if (Files.isSymbolicLink(dir.toPath())) return null;
            String[] names = dir.list();
            if (names == null) return null;
            for (String name : names) {
                if (!name.matches("(quick|slot[1-9][0-9]?)(\\.old)?")) continue;
                File slot = new File(dir, name);
                try {
                    BasicFileAttributes info = Files.readAttributes(slot.toPath(),
                            BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS);
                    if (!info.isDirectory()) continue;
                    if (hint == null) hint = new StateHint();
                    if (name.endsWith(".old") && (!Files.notExists(
                            new File(dir, name.substring(0, name.length() - 4)).toPath(), LinkOption.NOFOLLOW_LINKS)
                            || !Files.isRegularFile(new File(slot, "OOT3DSST").toPath(), LinkOption.NOFOLLOW_LINKS)))
                        continue;
                    if (!Files.isRegularFile(new File(slot, "guest.bin").toPath(), LinkOption.NOFOLLOW_LINKS)
                            || !Files.isRegularFile(new File(slot, "renderer.bin").toPath(), LinkOption.NOFOLLOW_LINKS))
                        continue;
                    int order = hint.saved == null ? 1 : info.lastModifiedTime().compareTo(hint.saved);
                    if (order > 0 || (order == 0 && name.compareTo(hint.name) < 0)) {
                        hint.name = name;
                        hint.saved = info.lastModifiedTime();
                    }
                } catch (IOException ignored) {
                    // A disappearing slot does not hide another slot's timestamp.
                }
            }
        } catch (SecurityException unavailable) {
            return null;
        }
        return hint;
    }

    private String stateDetails(String name, Instant saved) {
        String slot = name.startsWith("quick")
                ? words("Quick", "Schnellspeicher", "Sauvegarde rapide", "Guardado rápido", "Salvataggio rapido")
                : words("Slot", "Platz", "Emplacement", "Ranura", "Slot") + " " + name.substring(4).replace(".old", "");
        return slot + "   /   " + dateTime(saved);
    }

    private String continueLabel() {
        return words("Continue", "Fortsetzen", "Continuer", "Continuar", "Continua");
    }

    private void checkState(String pin) {
        reset();
        checkingGame = true;
        back = () -> {
            verification.interrupt();
            verification = null;
            showHome();
        };
        item(cancelLabel(), back);
        show(words("Checking state", "Prüfe Speicherpunkt", "Vérification de la sauvegarde",
                   "Verificando estado", "Verifica stato"));
        verification = new Thread(() -> {
            Thread worker = Thread.currentThread();
            String result = app.checkState(pin);
            app.runOnUiThread(() -> {
                if (verification != worker || app.isDestroyed() || app.isFinishing()) return;
                verification = null;
                if (worker.isInterrupted() || !app.isResumedForLauncher()) showHome();
                else stateResult(pin, result);
            });
        }, "state-check");
        verification.start();
    }

    private void stateResult(String pin, String token) {
        reset();
        if (token.isEmpty() || (!pin.isEmpty() && !token.equals(pin))) {
            item(playLabel(), () -> app.launchChoice(null));
            backItem(this::showHome);
            String reason = pin.isEmpty()
                    ? words("No compatible state", "Kein passender Speicherpunkt",
                            "Aucune sauvegarde compatible", "No hay estados compatibles",
                            "Nessuno stato compatibile")
                    : words("Cannot resume this state", "Speicherpunkt nicht mehr verfügbar",
                            "Reprise impossible", "No se puede continuar", "Impossibile continuare");
            show(reason + "\n" + words("Check the game, resolution and saves.",
                    "Prüfe Spiel, Auflösung und Spielstände.", "Vérifiez le jeu, la résolution et les sauvegardes.",
                    "Revisa el juego, la resolución y las partidas.", "Verifica gioco, risoluzione e salvataggi."));
            return;
        }
        String[] parts = token.split("\\|", 3);
        if (!pin.isEmpty()) {
            app.resumeState(parts[0]);
            return;
        }
        String details = stateDetails(parts[0], Instant.ofEpochSecond(Long.parseLong(parts[1])));
        picture = new File(new File(states, parts[0]), "picture.ppm").getPath();
        item(continueLabel(), () -> checkState(token));
        item(playLabel(), () -> app.launchChoice(null));
        backItem(this::showHome);
        show(regions.get(0) + "   /   " + details);
    }

    private void showHome() {
        update = null;
        if (home == null) opened = pausedAt = SystemClock.uptimeMillis();
        reset();
        // The installed game is always first. Leaving the ROM picker
        // discards its selection, so Play can never start a replacement.
        selected = 0;
        String saved = lastSave == 0 ? "" : dateTime(Instant.ofEpochMilli(lastSave));
        home = new String[] {model, installedVersion, regions.get(0), saved, freeSpace(usableBytes)};
        item(playLabel(), () -> app.launchChoice(null));
        if (stateHint != null) {
            String details = "";
            if (stateHint.saved != null) {
                details = "\t" + stateDetails(stateHint.name, stateHint.saved.toInstant());
                thumbnailRow = items.size();
                thumbnail = new File(new File(states, stateHint.name), "picture.ppm").getPath();
            }
            item(continueLabel() + details, () -> checkState(""));
        }
        item(words("Options", "Optionen", "Options", "Opciones", "Opzioni"), this::menu);
        back = app::finish;
        item(words("Exit", "Verlassen", "Quitter", "Salir", "Esci"), back);
        cursor = homeCursor < 0 ? items.size() - 2 : homeCursor;
        show("");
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
                        "Ordner nicht verfügbar. Prüfe den Dateizugriff.",
                        "Dossier inaccessible. Vérifiez les autorisations.",
                        "Carpeta inaccesible. Revisa los permisos.",
                        "Cartella inaccessibile. Verifica i permessi.");
            } else if (error.isEmpty()) {
                copyGuide();
                title = "";
            } else {
                title = shortName(invalidName) + "\n" + issue(error) + "\n\n" + location
                        + "\n.cci / .3ds   USA / EUR / JPN";
            }
            waitingForRom = files.isEmpty();
            search();
            chooseRomItem();
        } else {
            File rom = files.get(selected);
            String name = rom == null ? installed.name : rom.getName();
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
            }
            title += "\n\n" + shortName(name);
            // Keep Game on the second row when cycling between the installed
            // game and a ROM. The first row lines up with Cancel on replacement.
            if (rom == null) chooseRomItem();
            else installItem(name, regions.get(selected), () -> app.launchChoice(rom), this::menu);
            if (files.size() > 1)
                cycle(words("Game", "Spiel", "Jeu", "Juego", "Gioco")
                        + "  " + (selected + 1) + "/" + files.size(),
                        step -> selected = Math.floorMod(selected + step, files.size()));
            if (rom != null) chooseRomItem();
        }
        options = !folderUnavailable && installed != null;
        String group = options ? "\t" : "";
        firstSetting = items.size();
        item(guide == null ? group + storageLabel()
                : words("Change storage", "Speicherort wechseln", "Changer le stockage",
                        "Cambiar memoria", "Cambia memoria"), app::chooseStorage);
        languageItem();
        if (options) {
            String titleAuto = words("Automatic start", "Autostart", "Démarrage auto",
                    "Inicio automático", "Avvio automatico");
            String value = autostart ? words("On", "Ein", "Oui", "Sí", "Sì")
                    : words("Off", "Aus", "Non", "No", "No");
            cycle(titleAuto + "  " + value, step -> {
                autostart = !autostart;
                prefs.edit().putBoolean("autostart", autostart).apply();
            });
        }
        item(group + words("Check installation", "Installation prüfen", "Vérifier l'installation",
                "Verificar instalación", "Verifica installazione"), this::checkInstallation);
        item(words("Check for updates", "Updates suchen",
                "Mises à jour", "Buscar actualizaciones", "Cerca aggiornamenti"), () -> {
            update = new UpdateDialog(true);
            update.check();
        });
        item(resetLabel(), this::confirmReset);
        if (options) item(progressLabel(), () -> progress("menu", ""));
        backItem(options ? this::showHome : app::finish);
        if (options && optionCursor < firstSetting)
            cursor = optionCursor < 0 ? items.size() + optionCursor : optionCursor;
        show(title);
    }

    private String progressLabel() {
        return words("Saves & backups", "Spielstände & Sicherungen", "Sauvegardes et copies",
                     "Partidas y copias", "Salvataggi e copie");
    }

    private void progress(String request, String previousPage) {
        if (request.equals("back")) {
            reopenOptions = true;
            scanPaused(); // Restored files can change both Last save and Continue.
            return;
        }
        reset();
        checkingGame = true;
        actions = progressLabel();
        show(words("Checking progress", "Prüfe Spielstände", "Vérification des données",
                   "Verificando datos", "Verifica dati"));
        String region = expectedRegion();
        verification = new Thread(() -> {
            Thread worker = Thread.currentThread();
            String page = app.progress(request, region, language);
            app.runOnUiThread(() -> {
                if (verification != worker || app.isDestroyed() || app.isFinishing()) return;
                verification = null;
                reset();
                if (page == null) {
                    backItem(() -> progress("back", request));
                    show(storageAdvice());
                    return;
                }
                String[] lines = page.split("\n");
                for (int i = 1; i < lines.length; ++i) {
                    String[] row = lines[i].split("\\|", 2);
                    if (row[0].equals(previousPage) && !previousPage.equals("menu")) cursor = items.size();
                    item(row[1], () -> progress(row[0], request));
                }
                back = () -> progress(request.equals("menu") || items.isEmpty() ? "back" : "menu", request);
                show(lines[0].replace('\t', '\n'));
            });
        }, "progress-transfer");
        verification.start();
    }

    enum Check { OK, APP, STORAGE, MISSING, DAMAGED }

    private String expectedRegion() {
        GameStore.Title title = installed != null ? installed : incomplete;
        return title == null ? "?" : title.region;
    }

    private void checkInstallation() {
        reset();
        checkingGame = true;
        back = () -> {
            verification.interrupt();
            verification = null;
            menu();
        };
        item(cancelLabel(), back);
        show(words("Checking installation", "Prüfe Installation", "Vérification de l'installation",
                "Verificando instalación", "Verifica installazione"));
        String region = expectedRegion();
        verification = new Thread(() -> {
            Thread worker = Thread.currentThread();
            Check result = app.checkInstallation(region, percent -> app.runOnUiThread(() -> {
                if (verification != worker || worker.isInterrupted()) return;
                importPercent = percent;
                panels[0].invalidate();
            }));
            app.runOnUiThread(() -> {
                if (verification != worker || app.isDestroyed() || app.isFinishing()) return;
                verification = null;
                if (worker.isInterrupted()) menu();
                else checkResult(result);
            });
        }, "installation-check");
        verification.start();
    }

    private String storageAdvice() {
        return card ? words("Insert this SD card and try again.", "Lege diese SD-Karte ein und versuche es erneut.",
                "Insérez cette carte SD et réessayez.", "Inserta esta tarjeta SD y vuelve a intentarlo.",
                "Inserisci questa scheda SD e riprova.")
                : words("Check file access and try again.", "Prüfe den Dateizugriff und versuche es erneut.",
                        "Vérifiez les autorisations et réessayez.", "Revisa los permisos y vuelve a intentarlo.",
                        "Verifica i permessi e riprova.");
    }

    private void checkResult(Check result) {
        reset();
        String message;
        switch (result) {
            case OK:
                message = words("Installation OK", "Installation in Ordnung", "Installation correcte",
                        "Instalación correcta", "Installazione corretta");
                item(playLabel(), () -> app.launchChoice(null));
                break;
            case APP:
                message = words("App files missing or damaged. Install Okarina.apk over the current app.",
                        "App-Dateien fehlen oder sind beschädigt. Installiere Okarina.apk über die vorhandene App.",
                        "Fichiers absents ou endommagés. Installez Okarina.apk sur l'application actuelle.",
                        "Faltan archivos de la app o están dañados. Instala Okarina.apk sobre la app actual.",
                        "File dell'app mancanti o danneggiati. Installa Okarina.apk sopra l'app attuale.");
                break;
            case STORAGE:
                message = storageAdvice();
                item(storageLabel(), app::chooseStorage);
                search();
                break;
            default:
                message = result == Check.MISSING
                        ? words("Game files missing.", "Spieldateien fehlen.", "Fichiers du jeu absents.",
                                "Faltan archivos del juego.", "File di gioco mancanti.")
                        : words("Game files damaged.", "Spieldateien beschädigt.", "Fichiers du jeu endommagés.",
                                "Archivos del juego dañados.", "File di gioco danneggiati.");
                message += "\n" + repairAdvice();
                if (repairSource != null) {
                    message += "\n\n" + shortName(repairSource.getName());
                    item(words("Use folder ROM", "ROM aus Ordner", "ROM du dossier",
                            "ROM de la carpeta", "ROM della cartella"),
                            () -> repairPreview(new RomSource(repairSource), repairRegion));
                }
                chooseRepairItem();
                break;
        }
        backItem(this::menu);
        show(locationName(volumeId()) + "\n\n" + message);
    }

    private String repairAdvice() {
        String region = expectedRegion();
        return words("Choose a decrypted ROM to repair the game.", "Wähle eine entschlüsselte ROM zur Reparatur.",
                "Choisissez une ROM déchiffrée pour réparer le jeu.", "Elige una ROM descifrada para reparar el juego.",
                "Scegli una ROM decrittata per riparare il gioco.")
                + "\n.cci / .3ds   " + (supported(region) ? region : "USA / EUR / JPN");
    }

    private void chooseRepairItem() {
        item(chooseRomLabel(), app::chooseRepairRom);
    }

    void repairPreview(RomSource rom, String region) {
        reset();
        if (supported(expectedRegion()) && !expectedRegion().equals(region)) {
            chooseRepairItem();
            backItem(this::menu);
            show(words("Wrong region", "Falsche Region", "Région incorrecte", "Región incorrecta", "Regione errata")
                    + "  /  " + region + "\n\n" + repairAdvice());
            return;
        }
        back = this::menu;
        item(cancelLabel(), back);
        confirm(words("Repair", "Reparieren", "Réparer", "Reparar", "Ripara"), () -> app.repair(rom, region));
        show(words("Replace the installed game files?", "Installierte Spieldateien ersetzen?",
                    "Remplacer les fichiers du jeu ?", "¿Reemplazar los archivos del juego?",
                    "Sostituire i file di gioco?")
                + "\n" + locationName(volumeId()) + "  /  " + region + "\n" + shortName(rom.name)
                + "\n\n" + words("Okarina rebuilds and checks the game. It keeps saves, states, settings and the ROM.",
                    "Okarina installiert und prüft das Spiel neu. Spielstände, Speicherpunkte, Einstellungen und ROM bleiben erhalten.",
                    "Okarina réinstalle et vérifie le jeu. Sauvegardes, états, réglages et ROM sont conservés.",
                    "Okarina reinstala y verifica el juego. Conserva partidas, estados, ajustes y ROM.",
                    "Okarina reinstalla e verifica il gioco. Conserva salvataggi, stati, impostazioni e ROM."));
    }

    void repairFailed(String kind, File root, boolean available) {
        if (!available) {
            checkResult(Check.STORAGE);
            return;
        }
        reset();
        String message = issue(kind);
        if ("write".equals(kind)) {
            message += "\n\n" + selectedSpace(root);
            item(storageLabel(), app::chooseStorage);
        }
        chooseRepairItem();
        backItem(this::scanPaused);
        show(message);
    }

    void repaired() {
        reset();
        item(playLabel(), () -> app.launchChoice(null));
        backItem(this::scanPaused);
        show(words("Game repaired and checked.", "Spiel repariert und geprüft.", "Jeu réparé et vérifié.",
                "Juego reparado y verificado.", "Gioco riparato e verificato."));
    }

    private String resetLabel() {
        return words("Reset graphics cache", "Grafik-Cache leeren", "Vider le cache graphique",
                "Borrar caché gráfica", "Svuota cache grafica");
    }

    private void confirmReset() {
        reset();
        back = this::menu;
        item(cancelLabel(), back);
        confirm(resetLabel(), () -> {
            boolean ok = app.resetGraphics();
            reset();
            backItem(this::menu);
            show(ok ? words("Graphics cache cleared.", "Grafik-Cache geleert.", "Cache graphique vidé.",
                    "Caché gráfica borrada.", "Cache grafica svuotata.")
                    : words("Cannot clear graphics cache.", "Grafik-Cache konnte nicht geleert werden.",
                            "Échec de la suppression du cache.", "Error al borrar la caché.",
                            "Impossibile svuotare la cache.") + "\n" + storageAdvice());
        });
        show(resetLabel() + "?\n" + locationName(volumeId()) + "\n\n"
                + words("The next start may take longer.", "Der nächste Start kann länger dauern.",
                        "Le prochain démarrage peut prendre plus de temps.", "El próximo inicio puede tardar más.",
                        "Il prossimo avvio potrebbe richiedere più tempo."));
    }

    // Leave room for both names and the warning, even on the smaller panel.
    private static String shortName(String name) {
        name = name.replace('\n', ' ').replace('\r', ' ');
        if (name.codePointCount(0, name.length()) <= 60) return name;
        return name.substring(0, name.offsetByCodePoints(0, 29)) + "..."
                + name.substring(name.offsetByCodePoints(name.length(), -28));
    }

    private String cancelLabel() {
        return words("Cancel", "Abbrechen", "Annuler", "Cancelar", "Annulla");
    }

    static boolean supported(String id) {
        return "USA".equals(id) || "EUR".equals(id) || "JPN".equals(id);
    }

    private String chooseRomLabel() {
        return words("Choose ROM", "ROM auswählen", "Choisir une ROM", "Elegir ROM", "Scegli ROM");
    }

    private void chooseRomItem() {
        item(chooseRomLabel(), () -> {
            // Returning from DocumentsUI must not trigger the empty folder's resume scan.
            waitingForRom = false;
            app.chooseRom();
        });
    }

    void afterDocumentScan(Runnable result) {
        pauseNextScan = true;
        pendingDocument = result;
    }

    void documentCancelled() {
        menu();
    }

    void readingRom(Runnable cancel) {
        reset();
        back = cancel;
        item(cancelLabel(), cancel);
        show(words("Checking game file", "Prüfe Spieldatei", "Vérification du fichier",
                "Verificando archivo", "Verifica file"));
    }

    void documentPreview(String name, String region, Runnable install) {
        reset();
        installItem(name, region, install, () -> documentPreview(name, region, install));
        backItem(this::menu);
        show(words("Selected ROM", "Ausgewählte ROM", "ROM sélectionnée", "ROM elegida", "ROM selezionata")
                + "  /  " + region + "\n" + shortName(name) + "\n\n"
                + words("Install to", "Installationsziel", "Destination", "Destino", "Destinazione")
                + "  /  " + locationName(volumeId()) + "\n" + selectedSpace(importRoot) + "\n\n"
                + words("The original file stays in place.", "Die Originaldatei bleibt erhalten.",
                        "Le fichier d'origine reste en place.", "Se conserva el archivo original.",
                        "Il file originale viene conservato."));
    }

    private void installItem(String name, String region, Runnable install, Runnable cancel) {
        item(words("Install & Play", "Installieren + Spielen", "Installer et jouer",
                "Instalar y jugar", "Installa e gioca"), () -> {
            if (installed == null && incomplete == null) install.run();
            else confirmReplacement(name, region, install, cancel);
        });
    }

    private void confirmReplacement(String name, String region, Runnable install, Runnable cancel) {
        reset();
        back = cancel;
        item(cancelLabel(), back);
        confirm(words("Replace & Play", "Ersetzen + Spielen", "Remplacer et jouer",
                "Reemplazar y jugar", "Sostituisci e gioca"), install);
        GameStore.Title previous = installed != null ? installed : incomplete;
        show(words("Replace installed game?", "Installiertes Spiel ersetzen?",
                    "Remplacer le jeu installé ?", "¿Reemplazar el juego instalado?",
                    "Sostituire il gioco installato?")
                + "\n" + locationName(volumeId()) + "\n\n"
                + words("Installed", "Installiert", "Jeu installé", "Instalado", "Installato")
                + "  /  " + previous.region + "\n" + shortName(previous.name) + "\n\n"
                + words("New", "Neu", "Nouveau jeu", "Nuevo", "Nuovo")
                + "  /  " + region + "\n" + shortName(name) + "\n\n"
                + words("To switch back, you need the previous ROM.",
                        "Für den Wechsel zurück brauchst du die alte ROM.",
                        "Il faut l'ancienne ROM pour revenir à ce jeu.",
                        "Para volver, necesitas la ROM anterior.",
                        "Per tornare indietro serve la ROM precedente."));
    }

    boolean waitingForRom() { return waitingForRom; }

    private void search() {
        item(words("Search again", "Erneut suchen", "Rechercher", "Buscar", "Cerca"), app::scanAgain);
    }

    private void activate(Runnable action) {
        cancelGestures();
        // Options moves when Continue becomes available after a restore.
        if (home != null) homeCursor = cursor == items.size() - 2 ? -1 : cursor;
        // A rescan can change the number of ROM actions above the fixed settings.
        if (options && action != back) optionCursor = cursor < firstSetting ? cursor : cursor - items.size();
        action.run();
    }

    boolean goBack() {
        if (back == null) return false;
        pauseCountdown();
        activate(back);
        return true;
    }

    private void move(int bit) {
        cursor = Math.floorMod(cursor + (bit == Input.UP ? -1 : 1), items.size());
        panels[1].invalidate();
    }

    private void direction(int bit) {
        cancelGestures();
        if (items.isEmpty()) return;
        pauseCountdown();
        if (bit == Input.UP || bit == Input.DOWN) {
            move(bit);
            if (items.size() > 4) {
                repeatBit = bit;
                repeatSince = SystemClock.uptimeMillis();
                panels[1].postDelayed(repeat, 350);
            }
        } else if (previous.containsKey(cursor)) {
            activate(bit == Input.LEFT ? previous.get(cursor) : items.get(cursor));
        }
    }

    boolean key(KeyEvent event) {
        int bit = Input.bit(event.getKeyCode());
        if (bit == 0) return false;
        if ((event.isCanceled() || event.getAction() == KeyEvent.ACTION_UP) && bit == repeatBit)
            cancelGestures();
        if (event.isCanceled()) {
            if (bit == heldKey) heldKey = 0;
        } else if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
            if (bit == Input.SELECT && automatic) {
                pauseCountdown();
            } else if (bit == Input.UP || bit == Input.DOWN || bit == Input.LEFT || bit == Input.RIGHT) {
                direction(bit);
            } else if ((bit == Input.A && !items.isEmpty()) || (bit == Input.B && back != null)) {
                pauseCountdown();
                cancelGestures();
                heldKey = bit;
            }
        } else if (event.getAction() == KeyEvent.ACTION_UP && bit == heldKey) {
            activate(bit == Input.B ? back : items.get(cursor));
        }
        return true;
    }

    // The RG DS sends the D-pad as joystick hat axes. A quick tap can
    // arrive entirely in the history of one Android motion event.
    boolean motion(MotionEvent event) {
        if (!event.isFromSource(InputDevice.SOURCE_JOYSTICK) || event.getAction() != MotionEvent.ACTION_MOVE)
            return false;
        int n = event.getHistorySize();
        for (int i = 0; i <= n; i++) {
            float x = i == n ? event.getAxisValue(MotionEvent.AXIS_HAT_X)
                    : event.getHistoricalAxisValue(MotionEvent.AXIS_HAT_X, i);
            float y = i == n ? event.getAxisValue(MotionEvent.AXIS_HAT_Y)
                    : event.getHistoricalAxisValue(MotionEvent.AXIS_HAT_Y, i);
            int next = Pad.hatBits(x, y);
            if ((next & (Input.UP | Input.DOWN)) != 0) next &= Input.UP | Input.DOWN;
            if (next == hat) continue;
            if (repeatBit == hat && hat != 0) cancelGestures();
            hat = next;
            if (hat != 0) direction(hat);
        }
        return true;
    }

    boolean matchesSelection(RomSource rom, String region) {
        if (rom.file == null) return region.equals(rom.identification);
        return rom.file.equals(files.get(selected)) && region.equals(regions.get(selected));
    }

    void afterInstall(GameStore.Original source, boolean confirm) {
        reset();
        item(words("Keep and play", "Behalten + Spielen", "Garder et jouer",
                "Conservar y jugar", "Conserva e gioca"), () -> app.launchChoice(null));
        String title;
        if (confirm) {
            // A second A press or a second tap on the same row backs out.
            backItem(() -> afterInstall(source, false));
            item(words("Delete and play", "Löschen + Spielen",
                    "Supprimer et jouer", "Borrar y jugar", "Elimina e gioca"), () -> verifyOriginal(source));
            cursor = 1;
            title = words("Permanently delete the original ROM?",
                    "Original-ROM endgültig löschen?", "Supprimer la ROM définitivement ?",
                    "¿Borrar la ROM para siempre?", "Eliminare la ROM per sempre?")
                    + "\n" + words("Keep a backup for reinstalling.", "Kopie zur Neuinstallation behalten.",
                            "Gardez une copie pour réinstaller.", "Guarda una copia para reinstalar.",
                            "Conserva una copia per reinstallare.");
        } else {
            back = this::scanPaused;
            item(words("Delete ROM...", "ROM löschen...", "Supprimer la ROM...",
                    "Borrar ROM...", "Elimina ROM..."), () -> afterInstall(source, true));
            title = words("Game installed", "Spiel installiert", "Jeu installé", "Juego instalado",
                    "Gioco installato") + "\n" + words("Original ROM", "Original-ROM", "ROM originale",
                            "ROM original", "ROM originale");
        }
        show(title + "\n\n" + locationName(volumeId()) + " / " + SharedFolder.NAME
                + "\n" + shortName(source.file.getName()) + "\n" + sizeMiB(source.size()));
    }

    private void verifyOriginal(GameStore.Original source) {
        reset();
        actions = words("Please wait", "Bitte warten", "Veuillez patienter", "Espera un momento", "Attendi");
        show(words("Checking original ROM", "Prüfe Original-ROM", "Vérification de la ROM originale",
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
        back = this::scanPaused;
        item(words("Continue", "Weiter", "Continuer", "Continuar", "Continua"), () -> app.launchChoice(null));
        show(words("ROM not deleted. Check file and storage.",
                "ROM nicht gelöscht. Prüfe Datei und Speicher.",
                "ROM non supprimée. Vérifiez fichier et stockage.",
                "ROM no borrada. Revisa archivo y almacenamiento.",
                "ROM non eliminata. Controlla file e memoria."));
    }

    private String issue(String kind) {
        switch (kind) {
            case "not_card": return words("Choose a decrypted .cci or .3ds game file.",
                    "Wähle eine entschlüsselte .cci- oder .3ds-Datei.",
                    "Choisissez un jeu déchiffré .cci ou .3ds.",
                    "Elige un archivo .cci o .3ds descifrado.", "Scegli un file .cci o .3ds decrittato.");
            case "changed": return words("The file changed. Select the ROM again.",
                    "Die Datei hat sich geändert. Wähle die ROM erneut aus.",
                    "Le fichier a changé. Sélectionnez à nouveau la ROM.",
                    "El archivo ha cambiado. Elige la ROM de nuevo.",
                    "Il file è cambiato. Seleziona di nuovo la ROM.");
            case "unreadable": return words("Cannot read the file. Choose a local file or copy it to the folder.",
                    "Datei nicht lesbar. Wähle eine lokale Datei oder kopiere sie in den Ordner.",
                    "Fichier illisible. Sélectionnez un fichier local ou copiez-le dans le dossier.",
                    "No se puede leer. Elige un archivo local o cópialo en la carpeta.",
                    "File illeggibile. Scegli un file locale o copialo nella cartella.")
                    + "\n" + locationName(volumeId()) + " / " + SharedFolder.NAME;
            case "picker": return words("Cannot open the file picker. Copy the ROM to the game folder.",
                    "Dateiauswahl nicht verfügbar. Kopiere die ROM in den Spielordner.",
                    "Sélecteur indisponible. Copiez la ROM dans le dossier du jeu.",
                    "Selector no disponible. Copia la ROM en la carpeta del juego.",
                    "Selettore non disponibile. Copia la ROM nella cartella del gioco.");
            case "foreign": return words("Another game", "Anderes Spiel", "Autre jeu", "Otro juego", "Altro gioco");
            case "revision": return words("Unsupported revision", "Unbekannte Spielversion",
                    "Version incompatible", "Version incompatible", "Versione non supportata");
            case "encrypted": return words("Encrypted file", "Datei verschlüsselt",
                    "Fichier chiffré", "Archivo cifrado", "File cifrato");
            case "cut_short":
            case "verif": return words("Incomplete or damaged ROM. Choose another copy.",
                    "ROM unvollständig oder beschädigt. Wähle eine andere Kopie.",
                    "ROM incomplète ou endommagée. Choisissez une autre copie.",
                    "ROM incompleta o dañada. Elige otra copia.",
                    "ROM incompleta o danneggiata. Scegli un'altra copia.");
            case "interrupted": return words("Import interrupted. Previous installation verified.",
                    "Import unterbrochen. Bisherige Installation geprüft.",
                    "Importation interrompue. Installation précédente vérifiée.",
                    "Importación interrumpida. Instalación anterior verificada.",
                    "Importazione interrotta. Installazione precedente verificata.");
            case "stopped": return words("Cancelled. Select the ROM again to retry.",
                    "Abgebrochen. Wähle die ROM für einen neuen Versuch erneut aus.",
                    "Annulé. Sélectionnez à nouveau la ROM pour réessayer.",
                    "Cancelado. Vuelve a seleccionar la ROM para reintentarlo.",
                    "Annullato. Seleziona di nuovo la ROM per riprovare.");
            case "write": return words("Cannot save the game. Check available storage.",
                    "Speichern fehlgeschlagen. Prüfe den freien Speicher.",
                    "Écriture impossible. Vérifiez l'espace libre.",
                    "No se puede guardar. Comprueba el espacio libre.",
                    "Scrittura non riuscita. Controlla lo spazio libero.");
            default: return words("Check the game file and copy it again.",
                    "Prüfe die Spieldatei und kopiere sie erneut.",
                    "Vérifiez le fichier et recopiez-le.", "Revisa el archivo y vuelve a copiarlo.",
                    "Controlla il file e copialo di nuovo.");
        }
    }

    void refusal(String kind, File root, boolean canPlay) {
        reset();
        String message = issue(kind);
        if (canPlay) {
            item(playLabel(), () -> app.launchChoice(null));
            message += "\n\n" + words("You can play the installed game.", "Du kannst das installierte Spiel starten.",
                    "Vous pouvez jouer au jeu installé.", "Puedes jugar al juego instalado.",
                    "Puoi avviare il gioco installato.");
        }
        search();
        chooseRomItem();
        if ("write".equals(kind)) {
            message += "\n\n" + selectedSpace(root);
            item(storageLabel(), app::chooseStorage);
        }
        // The source or the card may have changed since confirmation.
        backItem(installed != null ? this::scanPaused : this::menu);
        show(message);
    }

    void checkingRepair() {
        reset();
        checkingGame = true;
        back = app::cancelImport;
        item(cancelLabel(), back);
        show(words("Checking repaired files", "Prüfe reparierte Dateien", "Vérification des fichiers réparés",
                "Verificando archivos reparados", "Verifica file riparati"));
    }

    private void startup(String device) {
        stopTimer();
        update = null;
        reset();
        home = new String[] {device, installedVersion, "", ""};
        panels[0].show("");
        panels[1].rows[1] = 0;
    }

    void progress(int percent) {
        // The last progress callback counts verified bytes. File sync,
        // executable creation and publication still have to complete.
        ImportStep step = percent >= 100 ? ImportStep.INSTALL : ImportStep.GAME;
        if (step != importStep) {
            if (importStep == null) opened = SystemClock.uptimeMillis();
            startup(model);
            importStep = step;
            if (step == ImportStep.GAME) {
                back = app::cancelImport;
                items.add(back); // The shared renderer draws the Cancel row.
            }
            panels[1].show(step == ImportStep.INSTALL ? locationName(volumeId()) : "");
        }
        // Keep the touch layout and any pending Cancel gesture across updates.
        if (step == ImportStep.GAME) {
            importPercent = percent;
            panels[1].invalidate();
        }
    }

    void graphics(boolean dds, int stage, int current, int count) {
        // Keep the title animation clock through installation and the surface handoff.
        if (phase < 0) startup(dds ? "RG DDS" : "RG DS");
        phase = stage;
        done = current;
        total = count;
        panels[1].show("");
    }

    void finishGraphics(Runnable next) {
        if (phase < 0) { next.run(); return; }
        final long finishTime = finished = SystemClock.uptimeMillis();
        panels[0].invalidate();
        panels[1].invalidate();
        panels[0].postDelayed(() -> {
            if (finished != finishTime || app.isDestroyed() || app.isFinishing()) return;
            hide();
            next.run();
        }, flashDuration());
    }
}
