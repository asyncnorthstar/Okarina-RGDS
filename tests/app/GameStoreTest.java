package dev.okarina.app;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.attribute.FileTime;
import java.nio.file.attribute.PosixFilePermissions;

public final class GameStoreTest {
    private static void checkTitle(GameStore store, String name, String region) {
        GameStore.Title title = store.title(new GameStore.Title("legacy.3ds", "USA"));
        if (!name.equals(title.name) || !region.equals(title.region))
            throw new AssertionError("unexpected game label: " + title.name + " / " + title.region);
    }

    private static void writeProgress(Path volume, String value) throws IOException {
        Path folder = volume.resolve("Okarina-RGDS");
        Files.writeString(Files.createDirectories(folder.resolve("saves/savedata")).resolve("save"), value + " save");
        Files.writeString(Files.createDirectories(folder.resolve("states/quick")).resolve("state"), value + " state");
    }

    private static void checkProgress(Path volume, String value) throws IOException {
        Path folder = volume.resolve("Okarina-RGDS");
        if (!Files.readString(folder.resolve("saves/savedata/save")).equals(value + " save")
                || !Files.readString(folder.resolve("states/quick/state")).equals(value + " state"))
            throw new AssertionError("replacement changed progress on " + volume);
    }

    public static void main(String[] args) throws IOException {
        Path root = Files.createTempDirectory(Path.of(args[0]), "game-store");
        Path files = Files.createDirectory(root.resolve("files"));
        Path external = Files.createDirectory(root.resolve("sd"));
        writeProgress(root, "internal");
        writeProgress(external, "card");
        GameStore store = new GameStore(files.toFile());
        Path live = files.resolve("game"), old = files.resolve("game.previous");
        Path next = store.staging.toPath();
        Files.writeString(Files.createDirectory(next).resolve("code.elf.part"), "first install");
        store.discardStaging();
        if (Files.exists(next)) throw new AssertionError("a failed first install has no game to verify");
        Files.createDirectory(next);
        Files.writeString(next.resolve("romfs.bin"), "internal USA");
        Files.writeString(next.resolve("code.elf"), "USA");
        Files.writeString(next.resolve("stamp"), "one");
        store.publish();
        checkTitle(store, "legacy.3ds", "USA");

        Path card = Files.createDirectory(external.resolve("app"));
        Path runtime = Files.createDirectory(files.resolve("card-private"));
        GameStore sd = new GameStore(runtime.toFile(), card.toFile());
        Path staged = Files.createDirectory(sd.staging.toPath());
        Path first = sd.prepareData().toPath().resolve("romfs.bin");
        Files.writeString(first, "one");
        Files.writeString(staged.resolve("code.elf"), "USA");
        sd.stageTitle("card.3ds", "USA");
        Files.writeString(staged.resolve("stamp"), "one");
        sd.publish();
        Path data = runtime.resolve("game/romfs.bin");
        if (!Files.isSameFile(data, first) || !first.startsWith(card))
            throw new AssertionError("the installed data is not on the card");

        Files.createDirectory(next);
        Files.writeString(next.resolve("romfs.bin.part"), "unfinished");
        try {
            store.publish();
            throw new AssertionError("an unfinished import replaced the live game");
        } catch (IOException expected) {
            if (!Files.readString(live.resolve("stamp")).equals("one")) throw expected;
        }
        Files.writeString(next.resolve("code.elf.part"), "unfinished");
        Files.writeString(next.resolve("stamp.tmp"), "unfinished");
        store.discardStaging();
        if (Files.exists(next.resolve("romfs.bin.part")) || Files.exists(next.resolve("code.elf.part"))
                || Files.exists(next.resolve("stamp.tmp")) || !Files.readString(live.resolve("stamp")).equals("one"))
            throw new AssertionError("an interrupted import kept partial files or changed the installed game");
        Files.writeString(next.resolve("romfs.bin"), "internal EUR");
        Files.writeString(next.resolve("code.elf"), "EUR");
        store.stageTitle("Europa.3ds", "EUR");
        Files.writeString(next.resolve("stamp"), "two");
        // Restart between the two renames, with a complete replacement waiting.
        Files.move(live, old);
        store = new GameStore(files.toFile());
        store.recover();
        checkTitle(store, "legacy.3ds", "USA");
        if (!Files.readString(live.resolve("stamp")).equals("one")
                || !Files.readString(live.resolve("romfs.bin")).equals("internal USA"))
            throw new AssertionError("interrupted rename lost the live game");
        store.publish();
        checkTitle(store, "Europa.3ds", "EUR");
        if (Files.exists(old) || !Files.readString(live.resolve("stamp")).equals("two"))
            throw new AssertionError("replacement did not finish");
        Files.createDirectory(old);
        Files.writeString(old.resolve("stamp"), "one");
        store.recover();
        if (Files.exists(old) || !Files.readString(live.resolve("stamp")).equals("two"))
            throw new AssertionError("cleanup after publication failed");

        checkTitle(sd, "card.3ds", "USA");
        if (!Files.isSameFile(data, first) || !Files.readString(data).equals("one")
                || !Files.readString(runtime.resolve("game/code.elf")).equals("USA"))
            throw new AssertionError("internal installation changed card game");
        Files.createDirectory(staged);
        Path second = sd.prepareData().toPath().resolve("romfs.bin");
        Files.writeString(second, "incomplete");
        Path partial = Files.writeString(second.resolveSibling("romfs.bin.part"), "unfinished");
        sd.stageTitle("Europäische Version.cci", "EUR");
        Files.move(runtime.resolve("game"), runtime.resolve("game.previous"));
        sd = new GameStore(runtime.toFile(), card.toFile());
        try {
            sd.discardStaging();
            throw new AssertionError("selected a slot before recovery");
        } catch (IOException expected) {
            if (!Files.readString(first).equals("one")) throw expected;
        }
        sd.recover();
        checkTitle(sd, "card.3ds", "USA");
        if (!Files.readString(data).equals("one")) throw new AssertionError("lost old card data");
        sd.discardStaging();
        if (Files.exists(second) || Files.exists(partial) || !Files.readString(data).equals("one"))
            throw new AssertionError("cancel must clear only the inactive slot");
        Files.writeString(sd.prepareData().toPath().resolve("romfs.bin"), "two");
        Files.writeString(staged.resolve("code.elf"), "EUR");
        sd.stageTitle("Europäische Version.cci", "EUR");
        Files.writeString(staged.resolve("stamp"), "two");
        sd.publish();
        checkTitle(sd, "Europäische Version.cci", "EUR");
        if (Files.exists(first) || !Files.isSameFile(data, second) || !Files.readString(data).equals("two"))
            throw new AssertionError("card replacement failed");
        checkTitle(store, "Europa.3ds", "EUR");
        if (!Files.readString(live.resolve("stamp")).equals("two")
                || !Files.readString(live.resolve("code.elf")).equals("EUR")
                || !Files.readString(live.resolve("romfs.bin")).equals("internal EUR"))
            throw new AssertionError("card installation changed internal game");

        Path rom = root.resolve("source.3ds");
        Files.writeString(rom, "original");
        GameStore.Original source = GameStore.Original.capture(rom.toFile());
        if (source == null || source.size() != 8 || !Files.readString(rom).equals("original"))
            throw new AssertionError("capturing the original must preserve it");
        Path replacement = Files.writeString(root.resolve("new.3ds"), "original");
        Files.setLastModifiedTime(replacement, Files.getLastModifiedTime(rom));
        Files.move(replacement, rom, java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        Files.createDirectory(staged);
        Path rejected = sd.prepareData().toPath().resolve("romfs.bin");
        Files.writeString(rejected, "staged");
        Files.writeString(staged.resolve("code.elf"), "pending");
        sd.stageTitle("new.3ds", "JPN");
        Files.writeString(staged.resolve("stamp"), "pending");
        if (sd.publish(source) || Files.exists(rejected) || Files.exists(staged.resolve("code.elf"))
                || Files.exists(staged.resolve("source")) || Files.exists(staged.resolve("stamp"))
                || !Files.readString(data).equals("two"))
            throw new AssertionError("a replacement before publication changed the installed game");
        checkTitle(sd, "Europäische Version.cci", "EUR");
        checkProgress(root, "internal");
        checkProgress(external, "card");
        Files.writeString(live.resolve("source"), "broken");
        checkTitle(store, "?", "?");
        if (source.deleteIfUnchanged() || !Files.readString(rom).equals("original"))
            throw new AssertionError("removed another file with the same size and timestamp");
        source = GameStore.Original.capture(rom.toFile());
        FileTime stamp = Files.getLastModifiedTime(rom);
        Files.writeString(rom, "modified");
        Files.setLastModifiedTime(rom, stamp);
        if (source.deleteIfUnchanged() || !Files.readString(rom).equals("modified"))
            throw new AssertionError("removed an in-place edit with unchanged size and timestamp");
        source = GameStore.Original.capture(rom.toFile());
        // The installation check runs after the last block was hashed.
        // Force a distinct ctime even on a filesystem with coarse timestamps.
        Object change = Files.getAttribute(rom, "unix:ctime");
        if (source.deleteIfUnchanged(() -> {
            long deadline = System.nanoTime() + 2_000_000_000L;
            Files.writeString(rom, "newbytes");
            Files.setLastModifiedTime(rom, stamp);
            while (change.equals(Files.getAttribute(rom, "unix:ctime"))) {
                if (System.nanoTime() > deadline) throw new AssertionError("ctime did not advance");
                java.util.concurrent.locks.LockSupport.parkNanos(10_000_000L);
                Files.setLastModifiedTime(rom, stamp);
            }
            return true;
        }) || !Files.readString(rom).equals("newbytes"))
            throw new AssertionError("removed a ROM edited after its last block was read");
        source = GameStore.Original.capture(rom.toFile());
        Files.writeString(rom, "edited");
        if (source.deleteIfUnchanged() || !Files.exists(rom))
            throw new AssertionError("removed a modified ROM");
        Path link = Files.createSymbolicLink(root.resolve("alias.3ds"), rom);
        if (GameStore.Original.capture(link.toFile()) != null)
            throw new AssertionError("offered to delete a symbolic link");
        source = GameStore.Original.capture(rom.toFile());
        Thread.currentThread().interrupt();
        try {
            if (source.deleteIfUnchanged() || !Files.exists(rom))
                throw new AssertionError("removed a ROM after interruption");
        } finally {
            Thread.interrupted();
        }
        var permissions = Files.getPosixFilePermissions(rom);
        try {
            Files.setPosixFilePermissions(rom, PosixFilePermissions.fromString("---------"));
            // Root can still read a mode-000 file.
            if (!Files.isReadable(rom) && (source.deleteIfUnchanged() || !Files.exists(rom)
                    || GameStore.Original.capture(rom.toFile()) != null))
                throw new AssertionError("accepted an unreadable ROM");
        } finally {
            Files.setPosixFilePermissions(rom, permissions);
        }
        if (!source.deleteIfUnchanged() || Files.exists(rom) || source.deleteIfUnchanged()
                || !Files.readString(data).equals("two"))
            throw new AssertionError("expected only the selected source to be removed once");
    }
}
